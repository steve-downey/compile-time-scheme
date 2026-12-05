// src/smd/cl/macroexpand/macro_lambda.hpp                         -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_MACROEXPAND_MACRO_LAMBDA_HPP
#define SRC_SMD_CL_MACROEXPAND_MACRO_LAMBDA_HPP

#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/macroexpand/expand.hpp>
#include <smd/cl/reader/datum.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <ranges>
#include <string_view>
#include <variant>

/// The macro lambda-list front end of DEFMACRO (CLHS 3.4.4).
///
/// A macro lambda list differs from an ordinary one in four ways: any
/// required, optional or rest position may hold a nested pattern; `&body`
/// spells `&rest`; a dotted tail spells `&rest`; and `&whole` and
/// `&environment` bind the whole form and the expansion environment.
/// Everything else — defaults evaluated left to right in the scope of earlier
/// parameters, supplied-p variables, keyword parsing, `&aux` and the arity
/// checks — is the ordinary binder's job already, so this front end does not
/// repeat it. It splits each pattern into ordinary lambda lists at its nested
/// patterns, and chains them with APPLY:
///
/// ```lisp
/// (defmacro m ((a b) &optional (c (+ a b))) body)
/// ;; becomes
/// (function
///  (lambda (#:form #:env)
///    (apply (function (lambda (#:destructure &rest #:rest)
///             (apply (function (lambda (a b)
///                      (apply (function (lambda (&optional (c (+ a b)))
///                               body))
///                             #:rest)))
///                    #:destructure)))
///           (cdr #:form))))
/// ```
///
/// Each split closes a segment with a fresh `&rest` variable, so the
/// elements after a nested pattern are bound after that pattern's variables
/// and their initializers can see them. A pattern that receives too many or
/// too few elements is an ordinary arity error raised during expansion.
namespace smd::cl::macroexpand {

/// A DEFMACRO form, translated: the macro's name and the source of its
/// expansion function, a `(FUNCTION (LAMBDA (form environment) ...))` datum.
template <class Tree> struct macro_definition {
    symbol::symbol_id name{}; ///< The name whose macro slot receives it.
    Tree function{};          ///< Source for the expansion function.
};

/// Translates the DEFMACRO form at the root of @p definition.
///
/// Destructuring is supported in required, optional and rest positions.
/// `&whole` may begin any pattern; `&environment` may appear once, in the
/// top-level pattern only. Destructuring a keyword parameter is diagnosed.
/// @tparam Tree The output tree; at least as large as @p definition's.
template <class Tree, class Source, class SymbolTable>
[[nodiscard]] constexpr auto macro_function(Source const &definition,
                                            SymbolTable &symbols)
    -> foundation::result<macro_definition<Tree>>;

namespace detail {

/// One link of the APPLY chain: bind @c lambda_list from @c source.
struct binding_step {
    int lambda_list = -1;      ///< Output list node of the ordinary list.
    symbol::symbol_id source{}; ///< Variable holding the data; invalid means
                                ///< the enclosing pattern's own input.
    bool spread = true;         ///< APPLY to a list, or FUNCALL on one object.
    bool whole = false;         ///< Binds the pattern's input itself.
    bool environment = false;   ///< Binds the expansion environment.
};

inline constexpr int max_binding_steps = 32;
using binding_steps =
    foundation::static_vector<binding_step, max_binding_steps>;

/// How a lambda-list position is read.
enum class pattern_role { opaque, pattern, top_pattern, optional_spec };

/// Where an element of a pattern falls.
enum class section {
    required,
    optional,
    rest_name,
    after_rest,
    keyword,
    auxiliary,
    whole_name,
    environment_name
};

template <class Tree, class Symbols>
[[nodiscard]] constexpr auto marker(Tree const &tree, Symbols const &symbols,
                                    int index) -> std::string_view {
    if (!tree.is_leaf(index)) {
        return {};
    }
    auto const *name = std::get_if<reader::datum_symbol>(&tree.leaf(index));
    if (!name || !symbols.name(name->id).starts_with('&')) {
        return {};
    }
    return symbols.name(name->id);
}

/// The section a pattern's next element falls in after the marker @p word.
/// &ENVIRONMENT is handled by the caller, which must remember where to resume.
[[nodiscard]] constexpr auto after_marker(section current,
                                          std::string_view word) -> section {
    if (word == "&OPTIONAL")
        return section::optional;
    if (word == "&REST" || word == "&BODY")
        return section::rest_name;
    if (word == "&KEY" || word == "&ALLOW-OTHER-KEYS")
        return section::keyword;
    if (word == "&AUX")
        return section::auxiliary;
    if (word == "&WHOLE")
        return section::whole_name;
    return current;
}

[[nodiscard]] constexpr auto is_list(auto const &tree, int index) -> bool {
    return !tree.is_leaf(index) &&
           (tree.branch(index).tag == reader::datum_branch::list ||
            tree.branch(index).tag == reader::datum_branch::dotted_list);
}

/// Section of each element of a pattern, from the markers before it.
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto sections(Tree const &tree, Symbols const &symbols,
                                      int pattern)
    -> foundation::static_vector<section,
                                 (typename Tree::child_list{}).capacity()> {
    using column =
        foundation::static_vector<section,
                                  (typename Tree::child_list{}).capacity()>;
    auto const &children = tree.branch(pattern).children;
    bool const dotted =
        tree.branch(pattern).tag == reader::datum_branch::dotted_list;
    // The section to resume after an &environment variable rides along.
    struct position {
        column placed{};
        section current = section::required;
        section resume = section::required;
    };
    return std::ranges::fold_left(
               children | std::views::enumerate, position{},
               [&](position at, auto const &entry) {
                   auto const [ordinal, child] = entry;
                   bool const tail = dotted && static_cast<int>(ordinal) + 1 ==
                                                   children.size();
                   at.placed.push_back(tail ? section::rest_name : at.current);
                   auto const word = marker(tree, symbols, child);
                   if (word == "&ENVIRONMENT") {
                       at.resume = at.current;
                       at.current = section::environment_name;
                   } else if (!word.empty()) {
                       at.current = after_marker(at.current, word);
                   } else if (at.current == section::environment_name) {
                       at.current = at.resume;
                   } else if (at.current == section::rest_name) {
                       at.current = section::after_rest;
                   } else if (at.current == section::whole_name) {
                       at.current = section::required;
                   }
                   return at;
               })
        .placed;
}

} // namespace detail
} // namespace smd::cl::macroexpand

// 5ee36dc2-e041-4da8-bb44-1338e929e2d0
template <class Tree, class Source, class SymbolTable>
constexpr auto
smd::cl::macroexpand::macro_function(Source const &definition,
                                     SymbolTable &symbols)
    -> foundation::result<macro_definition<Tree>> {
    using namespace detail;
    using tag = reader::datum_branch;
    using children = typename Tree::child_list;
    int const root = definition.root();
    if (root < 0 || definition.is_leaf(root) ||
        definition.branch(root).tag != tag::list ||
        definition.branch(root).children.size() < 3) {
        return foundation::parse_error{
            {}, "defmacro requires a name and a lambda list"};
    }
    if (definition.size() > Tree{}.capacity()) {
        return foundation::parse_error{{}, "macro expansion output full"};
    }
    auto const &form = definition.branch(root).children;
    auto const *named = definition.is_leaf(form[1])
                            ? std::get_if<reader::datum_symbol>(
                                  &definition.leaf(form[1]))
                            : nullptr;
    if (!named) {
        return foundation::parse_error{{}, "defmacro name must be a symbol"};
    }
    int const list = form[2];
    bool const empty_list = [&] {
        if (!definition.is_leaf(list))
            return false;
        auto const *nil =
            std::get_if<reader::datum_symbol>(&definition.leaf(list));
        auto const id = symbols.find("NIL");
        return nil && id && nil->id == *id;
    }();
    if (!empty_list && !is_list(definition, list)) {
        return foundation::parse_error{
            {}, "a macro lambda list must be a list"};
    }

    // Generated syntax is appended after a copy of the definition, so every
    // source node keeps its index and is referenced at most once.
    builder<Tree, SymbolTable> ctx{
        Tree::from_nodes(definition.nodes(), root), symbols, 0};
    auto const fresh = [&](std::string_view name)
        -> foundation::result<symbol::symbol_id> {
        if (symbols.size() == symbols.capacity() ||
            symbols.name_chars_used() + static_cast<int>(name.size()) >
                symbols.name_chars_capacity()) {
            return foundation::parse_error{
                {}, "macro expansion fresh symbol storage full"};
        }
        return symbols.make_uninterned(name);
    };
    auto const variable = [&](symbol::symbol_id id) {
        return ctx.leaf(reader::datum_atom{reader::datum_symbol{id}});
    };

    auto const roles = foundation::scan_down<pattern_role>(
        definition, [&](Source const &within, int index,
                        pattern_role const *parent) {
            if (index == list && !empty_list)
                return pattern_role::top_pattern;
            if (!parent || *parent == pattern_role::opaque)
                return pattern_role::opaque;
            auto const link = within.link(index);
            if (*parent == pattern_role::optional_spec) {
                return link.ordinal == 0 && is_list(within, index)
                           ? pattern_role::pattern
                           : pattern_role::opaque;
            }
            auto const where =
                sections(within, symbols, link.parent)[link.ordinal];
            if (!is_list(within, index))
                return pattern_role::opaque;
            if (where == section::required || where == section::rest_name)
                return pattern_role::pattern;
            if (where == section::optional)
                return pattern_role::optional_spec;
            return pattern_role::opaque;
        });

    struct walk {
        binding_steps out;
        children segment;
        symbol::symbol_id source{};
        bool must_close = true;
        int baseline = 0; ///< Generated elements that need no step alone.
    };
    auto const too_many = foundation::parse_error{
        {}, "macro lambda list has too many nested patterns"};
    // Closes the current segment, then appends a nested pattern's steps
    // reading from @p input.
    auto const close = [&](walk state, binding_steps const &nested,
                           symbol::symbol_id input)
        -> foundation::result<walk> {
        if (state.out.size() + nested.size() + 1 > max_binding_steps)
            return too_many;
        auto const made = ctx.branch(tag::list, state.segment);
        if (!made.has_value())
            return made.error();
        state.out.push_back(binding_step{made.value(), state.source});
        state.out.append_range(nested | std::views::transform(
                                            [&](binding_step step) {
                                                if (!step.source.valid())
                                                    step.source = input;
                                                return step;
                                            }));
        state.segment = {};
        return state;
    };
    auto const append = [&](walk &state, int node) -> bool {
        if (state.segment.size() == state.segment.capacity())
            return false;
        state.segment.push_back(node);
        return true;
    };
    auto const wide =
        foundation::parse_error{{}, "macro expansion list too wide"};

    // The fold's answer is the top-level pattern's; an empty list has none.
    auto pattern = definition;
    pattern.set_root(list);
    // Paramorphism: markers and positions are read from the pattern itself.
    auto const steps = foundation::para_short<binding_steps>(
        pattern,
        [&](Source const &within, int index,
            auto const &layer) -> foundation::result<binding_steps> {
            auto const role = roles[index];
            if (role == pattern_role::opaque ||
                std::holds_alternative<reader::datum_atom>(layer))
                return binding_steps{};
            auto const &nested = std::get<foundation::branch_f<
                tag, binding_steps,
                (typename Source::child_list{}).capacity()>>(layer);
            if (role == pattern_role::optional_spec)
                return nested.children[0];
            bool const top = role == pattern_role::top_pattern;
            auto const &elements = within.branch(index).children;
            auto const where = sections(within, symbols, index);
            bool const dotted =
                within.branch(index).tag == tag::dotted_list;
            bool environment_seen = false;
            auto const walked = foundation::fold_left_short(
                std::views::zip(elements, nested.children, where) |
                    std::views::enumerate,
                walk{},
                [&](walk state,
                    auto const &entry) -> foundation::result<walk> {
                    auto const &[ordinal, row] = entry;
                    auto const &[element, inner, place] = row;
                    auto const word = marker(within, symbols, element);
                    if (word == "&WHOLE") {
                        if (ordinal != 0)
                            return foundation::parse_error{
                                {}, "&whole must begin a macro lambda list"};
                        return state;
                    }
                    if (word == "&ENVIRONMENT") {
                        if (!top || environment_seen)
                            return foundation::parse_error{
                                {}, "&environment may appear once, at top "
                                    "level"};
                        environment_seen = true;
                        return state;
                    }
                    if (word == "&BODY") {
                        auto const rest = ctx.named("&REST");
                        if (!rest.has_value())
                            return rest.error();
                        return append(state, rest.value())
                                   ? foundation::result<walk>{state}
                                   : foundation::result<walk>{wide};
                    }
                    if (!word.empty()) {
                        return append(state, element)
                                   ? foundation::result<walk>{state}
                                   : foundation::result<walk>{wide};
                    }
                    bool const tail =
                        dotted &&
                        static_cast<int>(ordinal) + 1 == elements.size();
                    if (tail) {
                        auto const rest = ctx.named("&REST");
                        if (!rest.has_value())
                            return rest.error();
                        if (!append(state, rest.value()))
                            return wide;
                    }
                    if (place == section::whole_name ||
                        place == section::environment_name) {
                        if (!within.is_leaf(element))
                            return foundation::parse_error{
                                {}, "&whole and &environment bind a variable"};
                        auto const single = ctx.branch(
                            tag::list, ctx.pack({element}));
                        if (!single.has_value())
                            return single.error();
                        if (state.out.size() == max_binding_steps)
                            return too_many;
                        binding_step const step{
                            single.value(), {}, false,
                            place == section::whole_name,
                            place == section::environment_name};
                        if (step.environment) {
                            binding_steps front;
                            front.push_back(step);
                            front.append_range(state.out);
                            state.out = front;
                        } else {
                            state.out.push_back(step);
                        }
                        return state;
                    }
                    if (roles[element] == pattern_role::pattern) {
                        auto const g = fresh("DESTRUCTURE");
                        if (!g.has_value())
                            return g.error();
                        auto const holder = variable(g.value());
                        if (!holder.has_value())
                            return holder.error();
                        if (!append(state, holder.value()))
                            return wide;
                        if (place == section::rest_name) {
                            // Keyword and auxiliary parameters after a rest
                            // pattern parse the same list, so the following
                            // segment rebinds it as an unused rest variable.
                            auto closed = close(state, inner, g.value());
                            if (!closed.has_value())
                                return closed;
                            auto next = closed.value();
                            auto const ignored = fresh("REST");
                            if (!ignored.has_value())
                                return ignored.error();
                            auto const rest = ctx.named("&REST");
                            if (!rest.has_value())
                                return rest.error();
                            auto const unused = variable(ignored.value());
                            if (!unused.has_value())
                                return unused.error();
                            next.segment.push_back(rest.value());
                            next.segment.push_back(unused.value());
                            next.source = g.value();
                            next.must_close = false;
                            next.baseline = 2;
                            return next;
                        }
                        auto const r = fresh("REST");
                        if (!r.has_value())
                            return r.error();
                        auto const rest = ctx.named("&REST");
                        if (!rest.has_value())
                            return rest.error();
                        auto const remainder = variable(r.value());
                        if (!remainder.has_value())
                            return remainder.error();
                        if (!append(state, rest.value()) ||
                            !append(state, remainder.value()))
                            return wide;
                        auto closed = close(state, inner, g.value());
                        if (!closed.has_value())
                            return closed;
                        auto next = closed.value();
                        next.source = r.value();
                        next.must_close = true;
                        next.baseline = 0;
                        return next;
                    }
                    if (roles[element] == pattern_role::optional_spec &&
                        !inner.empty()) {
                        // (pattern init supplied-p) becomes (g init supplied-p).
                        auto const g = fresh("DESTRUCTURE");
                        if (!g.has_value())
                            return g.error();
                        auto const holder = variable(g.value());
                        if (!holder.has_value())
                            return holder.error();
                        auto spec = ctx.pack({holder.value()});
                        spec.append_range(within.branch(element).children |
                                          std::views::drop(1));
                        auto const respelled = ctx.branch(tag::list, spec);
                        if (!respelled.has_value())
                            return respelled.error();
                        auto const r = fresh("REST");
                        if (!r.has_value())
                            return r.error();
                        auto const rest = ctx.named("&REST");
                        if (!rest.has_value())
                            return rest.error();
                        auto const remainder = variable(r.value());
                        if (!remainder.has_value())
                            return remainder.error();
                        if (!append(state, respelled.value()) ||
                            !append(state, rest.value()) ||
                            !append(state, remainder.value()))
                            return wide;
                        auto closed = close(state, inner, g.value());
                        if (!closed.has_value())
                            return closed;
                        auto next = closed.value();
                        auto const optional = ctx.named("&OPTIONAL");
                        if (!optional.has_value())
                            return optional.error();
                        next.segment.push_back(optional.value());
                        next.source = r.value();
                        next.must_close = true;
                        return next;
                    }
                    if (place == section::keyword && is_list(within, element)) {
                        auto const &spec = within.branch(element).children;
                        if (is_list(within, spec[0]) &&
                            within.branch(spec[0]).children.size() > 1 &&
                            is_list(within,
                                    within.branch(spec[0]).children[1]))
                            return foundation::parse_error{
                                {}, "destructuring a keyword parameter is "
                                    "not supported"};
                    }
                    return append(state, element)
                               ? foundation::result<walk>{state}
                               : foundation::result<walk>{wide};
                });
            return foundation::and_then(
                walked, [&](walk state) -> foundation::result<binding_steps> {
                    if (state.segment.size() <= state.baseline &&
                        !state.must_close)
                        return state.out;
                    return foundation::fmap(
                        [](walk const &closed) { return closed.out; },
                        close(state, {}, {}));
                });
        });
    if (!steps.has_value())
        return steps.error();

    auto const form_var = fresh("FORM");
    if (!form_var.has_value())
        return form_var.error();
    auto const environment_var = fresh("ENVIRONMENT");
    if (!environment_var.has_value())
        return environment_var.error();
    // An empty top-level list still checks that the call has no arguments.
    binding_steps chain = steps.value();
    if (empty_list) {
        auto const none = ctx.named("NIL");
        if (!none.has_value())
            return none.error();
        chain.push_back(binding_step{none.value()});
    }
    // The body is the innermost lambda's body; each step wraps what follows.
    children body;
    body.append_range(form | std::views::drop(3));
    auto const wrapped = foundation::fold_left_short(
        chain | std::views::reverse, body,
        [&](children inner,
            binding_step const &step) -> foundation::result<children> {
            if (inner.size() == inner.capacity())
                return wide;
            auto const source_id = step.environment ? environment_var.value()
                                   : step.source.valid() ? step.source
                                                         : form_var.value();
            bool const rest_of_form = !step.source.valid() && !step.whole &&
                                      !step.environment;
            return foundation::and_then(
                variable(source_id), [&](int source) {
                    auto const argument =
                        rest_of_form ? ctx.form("CDR", ctx.pack({source}))
                                     : foundation::result<int>{source};
                    return foundation::and_then(argument, [&](int data) {
                        auto lambda = ctx.pack({step.lambda_list});
                        lambda.append_range(inner);
                        return foundation::and_then(
                            ctx.form("LAMBDA", lambda), [&](int made) {
                                return foundation::and_then(
                                    ctx.form("FUNCTION", ctx.pack({made})),
                                    [&](int function) {
                                        return foundation::fmap(
                                            [](int call) {
                                                children one;
                                                one.push_back(call);
                                                return one;
                                            },
                                            ctx.form(step.spread ? "APPLY"
                                                                 : "FUNCALL",
                                                     ctx.pack({function,
                                                               data})));
                                    });
                            });
                    });
                });
        });
    if (!wrapped.has_value())
        return wrapped.error();
    auto const parameters = foundation::and_then(
        variable(form_var.value()), [&](int whole) {
            return foundation::and_then(
                variable(environment_var.value()), [&](int environment) {
                    return ctx.branch(tag::list,
                                      ctx.pack({whole, environment}));
                });
        });
    auto const function = foundation::and_then(parameters, [&](int params) {
        auto lambda = ctx.pack({params});
        lambda.append_range(wrapped.value());
        return foundation::and_then(ctx.form("LAMBDA", lambda), [&](int made) {
            return ctx.form("FUNCTION", ctx.pack({made}));
        });
    });
    return foundation::fmap(
        [&](int top) {
            ctx.out.set_root(top);
            return macro_definition<Tree>{named->id,
                                          detail::source_order(ctx.out)};
        },
        function);
}
// 5ee36dc2-e041-4da8-bb44-1338e929e2d0 end

#endif
