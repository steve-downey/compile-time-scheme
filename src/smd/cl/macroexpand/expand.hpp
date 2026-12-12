// src/smd/cl/macroexpand/expand.hpp                               -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_MACROEXPAND_EXPAND_HPP
#define SRC_SMD_CL_MACROEXPAND_EXPAND_HPP

#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/reader/datum.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>

namespace smd::cl::macroexpand {

/// Expansion budgets are independent of evaluation steps and output storage.
struct limits {
    int rewrites = 256;
};

/// Normalizes list backquotes, then expands executable host conditional macros.
/// Ordinary quoted forms and binding syntax remain opaque to host macros.
/// OutputNodes == 0 selects the input arena capacity; callers may supply more.
/// Each host macro occurrence consumes one rewrite. Capacity failures diagnose
/// output storage, list width, symbol entries or pooled name characters.
template <int OutputNodes = 0, int InputNodes, int MaxList, class SymbolTable>
[[nodiscard]] constexpr auto
expand(reader::datum_tree<InputNodes, MaxList> const &source,
       SymbolTable &symbols, limits budget = {})
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>>;

/// As @ref expand, first expanding calls to user-defined macros.
///
/// A call is a list in an executable position whose head symbol has a macro
/// definition. The leftmost outermost call expands first, so a macro sees
/// its arguments as written, including calls to other macros and host
/// conditionals. @p call_macro receives a tree whose root is the call and
/// returns the expansion; the expansion replaces the call and the search
/// repeats over the whole result, so a macro may return another macro call.
/// Each call consumes one rewrite from @p budget. DEFMACRO in an executable
/// position is diagnosed: definitions are processed only at top level.
///
/// @tparam Expander Callable: `result<Tree>(Tree const&)` for the output
///                  tree type.
template <int OutputNodes = 0, int InputNodes, int MaxList, class SymbolTable,
          class Expander>
[[nodiscard]] constexpr auto
expand_with(reader::datum_tree<InputNodes, MaxList> const &source,
            SymbolTable &symbols, Expander &&call_macro, limits budget = {})
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>>;

/// Normalizes list backquotes into the source forms that build them, as the
/// first stage of @ref expand. Macro calls then receive normalized data.
template <int OutputNodes = 0, int InputNodes, int MaxList, class SymbolTable>
[[nodiscard]] constexpr auto
normalize(reader::datum_tree<InputNodes, MaxList> const &source,
          SymbolTable &symbols, limits budget = {})
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>>;

/// A tree after @ref splice, with where each old node went.
template <class Tree>
struct spliced {
    Tree tree{}; ///< The new tree.
    foundation::static_vector<int, Tree{}.capacity()>
        moved{}; ///< New index of each old node, or -1 if it was dropped.
};

/// Replaces the subtree at @p target with a copy of @p replacement.
/// Emission follows @p tree's index order, so I1 and I2 are preserved and
/// nodes no longer reachable from the root are not copied. The replacement
/// root's new index is `moved[target]`.
template <class Tree>
[[nodiscard]] constexpr auto splice(Tree const &tree, int target,
                                    Tree const &replacement)
    -> foundation::result<spliced<Tree>>;

namespace detail {

/// The leftmost outermost user macro call in an executable position, or -1.
/// DEFMACRO there is diagnosed.
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto next_macro_call(Tree const &tree,
                                             Symbols const &symbols)
    -> foundation::result<int>;

template <int OutputNodes, int InputNodes, int MaxList, class SymbolTable>
[[nodiscard]] constexpr auto
expand_hosts(reader::datum_tree<InputNodes, MaxList> const &source,
             SymbolTable &symbols, limits budget)
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>>;

enum class host_macro {
    when,
    unless,
    conjunction,
    disjunction,
    conditional,
    selection,
    exit,
    value_binding, ///< MULTIPLE-VALUE-BIND.
    value_list,    ///< MULTIPLE-VALUE-LIST.
    value_prog1    ///< MULTIPLE-VALUE-PROG1.
};
enum class syntax {
    quote,
    declare,
    function,
    lambda,
    defun,
    let,
    let_star,
    setq,
    defvar,
    defparameter,
    block,
    return_from,
    cond,
    case_,
    tagbody,
    go,
    multiple_value_bind
};

enum class role {
    expression,
    opaque,
    lambda_list,
    parameter,
    binding_list,
    binding,
    function_operand,
    clause,
    case_clause,
    statement ///< An expression that must not become an atom: see
              ///< @ref guard_statement.
};

template <class Tree>
[[nodiscard]] constexpr auto head_id(Tree const &tree, int index)
    -> symbol::symbol_id;
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto roles(Tree const &tree, Symbols const &symbols)
    -> foundation::static_vector<role, Tree{}.capacity()>;

template <class Tree, class Symbols>
struct builder {
    Tree out{};
    Symbols &symbols;
    int remaining;
    using children = typename Tree::child_list;
    [[nodiscard]] static constexpr auto pack(std::initializer_list<int> values)
        -> children;
    [[nodiscard]] constexpr auto leaf(reader::datum_atom value)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto branch(reader::datum_branch tag,
                                        children values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto named(std::string_view name)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto form(std::string_view name, children values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto conditional(int test, int yes, int no)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto fresh(std::string_view name)
        -> foundation::result<symbol::symbol_id>;
    [[nodiscard]] constexpr auto disjunction(int test, int tail)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto clauses(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto selection(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto key_test(symbol::symbol_id key, int keys)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto function_named(std::string_view name)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto value_binding(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto value_forms(host_macro op,
                                             children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto rewrite(host_macro op, children const &values)
        -> foundation::result<int>;
};

/// Lower one template with a scheme, stopping at comma operands.
/// Literal fragments stay unquoted until an enclosing constructor needs them.
struct fragment {
    int node = -1;
    bool evaluated = false;
    bool splice = false;
};
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto backquote(builder<Tree, Symbols> &ctx, int root)
    -> foundation::result<int>;
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto
normalize_backquotes(Tree const &source, Symbols &symbols, limits budget)
    -> foundation::result<Tree>;

/// Returns @p node, wrapped in PROGN if it is an atom.
///
/// TAGBODY's tags are the atoms it was written with (CLHS TAGBODY): a
/// statement whose expansion is an atom is still a statement. The elaborator
/// sees only the expansion, so an atom there has to be made compound.
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto guard_statement(builder<Tree, Symbols> &ctx,
                                             int node)
    -> foundation::result<int>;

/// Reindex the reachable tree into left-to-right postorder, preserving I1/I2.
/// Generated parents may refer to earlier input subtrees in a different order;
/// subtree sizes and inherited offsets give each node its postorder position.
template <class Tree>
[[nodiscard]] constexpr auto source_order(Tree const &tree) -> Tree;

} // namespace detail
} // namespace smd::cl::macroexpand

// 55ebbb23-ce83-4066-9ca9-1f74480c9f15
template <class Tree>
constexpr auto smd::cl::macroexpand::detail::head_id(Tree const &tree,
                                                     int index)
    -> symbol::symbol_id {
    if (tree.is_leaf(index)) {
        return {};
    }
    auto const &branch = tree.branch(index);
    if (branch.tag != reader::datum_branch::list || branch.children.empty() ||
        !tree.is_leaf(branch.children[0])) {
        return {};
    }
    auto const *name =
        std::get_if<reader::datum_symbol>(&tree.leaf(branch.children[0]));
    return name ? name->id : symbol::symbol_id{};
}

template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::roles(Tree const &tree,
                                                   Symbols const &symbols)
    -> foundation::static_vector<role, Tree{}.capacity()> {
    constexpr std::array names{"QUOTE",
                               "DECLARE",
                               "FUNCTION",
                               "LAMBDA",
                               "DEFUN",
                               "LET",
                               "LET*",
                               "SETQ",
                               "DEFVAR",
                               "DEFPARAMETER",
                               "BLOCK",
                               "RETURN-FROM",
                               "COND",
                               "CASE",
                               "TAGBODY",
                               "GO",
                               "MULTIPLE-VALUE-BIND"};
    std::array<symbol::symbol_id, names.size()> ids{};
    std::ranges::transform(names, ids.begin(), [&](std::string_view name) {
        auto const found = symbols.find(name);
        return found ? *found : symbol::symbol_id{};
    });
    auto const named = [&](int index, syntax op) {
        auto const id = ids[static_cast<int>(op)];
        return id.valid() && head_id(tree, index) == id;
    };
    return foundation::scan_down<role>(tree, [&](Tree const &within, int index,
                                                 role const *parent) {
        if (index == within.root()) {
            return role::expression;
        }
        if (!parent || *parent == role::opaque) {
            return role::opaque;
        }
        auto const link = within.link(index);
        int const p = link.parent;
        if (*parent == role::binding_list) {
            return role::binding;
        }
        if (*parent == role::binding || *parent == role::parameter) {
            return link.ordinal == 1 ? role::expression : role::opaque;
        }
        if (*parent == role::lambda_list) {
            return role::parameter;
        }
        if (*parent == role::clause) {
            return role::expression;
        }
        if (*parent == role::case_clause) {
            return link.ordinal == 0 ? role::opaque : role::expression;
        }
        if (*parent == role::function_operand && !named(p, syntax::lambda)) {
            return role::opaque;
        }
        auto const tag = within.branch(p).tag;
        if (tag == reader::datum_branch::function) {
            return role::function_operand;
        }
        if (tag != reader::datum_branch::list) {
            return role::opaque;
        }
        if (named(p, syntax::quote) || named(p, syntax::declare)) {
            return role::opaque;
        }
        if (link.ordinal == 0) {
            return within.is_leaf(index) ? role::opaque
                                         : role::function_operand;
        }
        if (named(p, syntax::function)) {
            return role::function_operand;
        }
        if (named(p, syntax::lambda)) {
            return link.ordinal == 1 ? role::lambda_list : role::expression;
        }
        if (named(p, syntax::defun)) {
            return link.ordinal == 1   ? role::opaque
                   : link.ordinal == 2 ? role::lambda_list
                                       : role::expression;
        }
        if (named(p, syntax::let) || named(p, syntax::let_star)) {
            return link.ordinal == 1 ? role::binding_list : role::expression;
        }
        if (named(p, syntax::setq)) {
            return link.ordinal % 2 == 0 ? role::expression : role::opaque;
        }
        if (named(p, syntax::defvar) || named(p, syntax::defparameter)) {
            return link.ordinal == 2 ? role::expression : role::opaque;
        }
        if (named(p, syntax::block) || named(p, syntax::return_from)) {
            return link.ordinal == 1 ? role::opaque : role::expression;
        }
        if (named(p, syntax::go)) {
            return role::opaque;
        }
        if (named(p, syntax::multiple_value_bind)) {
            return link.ordinal == 1 ? role::opaque : role::expression;
        }
        if (named(p, syntax::tagbody)) {
            return within.is_leaf(index) ? role::opaque : role::statement;
        }
        if (named(p, syntax::cond)) {
            return role::clause;
        }
        if (named(p, syntax::case_)) {
            return link.ordinal == 1 ? role::expression : role::case_clause;
        }
        return role::expression;
    });
}

// 55ebbb23-ce83-4066-9ca9-1f74480c9f15 end

template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::pack(
    std::initializer_list<int> values) -> children {
    children result;
    result.append_range(values);
    return result;
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::leaf(
    reader::datum_atom value) -> foundation::result<int> {
    if (out.size() == out.capacity()) {
        return foundation::parse_error{{}, "macro expansion output full"};
    }
    return out.add_leaf(std::move(value));
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::branch(
    reader::datum_branch tag, children values) -> foundation::result<int> {
    if (out.size() == out.capacity()) {
        return foundation::parse_error{{}, "macro expansion output full"};
    }
    return out.add_branch(tag, std::move(values));
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::named(
    std::string_view name) -> foundation::result<int> {
    return foundation::and_then(
        symbol::intern_checked(symbols, name), [&](symbol::symbol_id id) {
            return leaf(reader::datum_atom{reader::datum_symbol{id}});
        });
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::form(
    std::string_view name, children values) -> foundation::result<int> {
    if (values.size() == values.capacity()) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    }
    return foundation::and_then(named(name), [&](int head) {
        auto all = pack({head});
        all.append_range(values);
        return branch(reader::datum_branch::list, std::move(all));
    });
}
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::conditional(int test,
                                                                  int yes,
                                                                  int no)
    -> foundation::result<int> {
    if constexpr (children{}.capacity() < 3) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    } else {
        return form("IF", pack({test, yes, no}));
    }
}
// b2207604-9847-458a-983e-c339953cf6de
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::fresh(
    std::string_view name) -> foundation::result<symbol::symbol_id> {
    if (symbols.size() == symbols.capacity() ||
        symbols.name_chars_used() + static_cast<int>(name.size()) >
            symbols.name_chars_capacity()) {
        return foundation::parse_error{
            {}, "macro expansion fresh symbol storage full"};
    }
    return symbols.make_uninterned(name);
}
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::disjunction(int test,
                                                                  int tail)
    -> foundation::result<int> {
    auto const made = fresh("OR-TEMP");
    if (!made.has_value()) {
        return made.error();
    }
    auto const temp = made.value();
    auto const variable = [&] {
        return leaf(reader::datum_atom{reader::datum_symbol{temp}});
    };
    return foundation::and_then(variable(), [&](int binding_name) {
        return foundation::and_then(
            branch(reader::datum_branch::list, pack({binding_name, test})),
            [&](int spec) {
                return foundation::and_then(
                    branch(reader::datum_branch::list, pack({spec})),
                    [&](int bindings) {
                        return foundation::and_then(
                            variable(), [&](int reference) {
                                return foundation::and_then(
                                    variable(), [&](int result) {
                                        return foundation::and_then(
                                            conditional(reference, result,
                                                        tail),
                                            [&](int body) {
                                                return form(
                                                    "LET",
                                                    pack({bindings, body}));
                                            });
                                    });
                            });
                    });
            });
    });
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::rewrite(
    host_macro op, children const &values) -> foundation::result<int> {
    if (remaining <= 0) {
        return foundation::parse_error{
            {}, "macro expansion rewrite limit exceeded"};
    }
    --remaining;
    auto const args = values | std::views::drop(1);
    if (op == host_macro::conditional) {
        return clauses(values);
    }
    if (op == host_macro::selection) {
        return selection(values);
    }
    if (op == host_macro::value_binding) {
        return value_binding(values);
    }
    if (op == host_macro::value_list || op == host_macro::value_prog1) {
        return value_forms(op, values);
    }
    if (op == host_macro::exit) {
        if (values.size() > 2) {
            return foundation::parse_error{{},
                                           "return takes an optional value"};
        }
        return foundation::and_then(named("NIL"), [&](int name) {
            auto operands = pack({name});
            operands.append_range(args);
            return form("RETURN-FROM", std::move(operands));
        });
    }
    if (op == host_macro::when || op == host_macro::unless) {
        if (args.empty()) {
            return foundation::parse_error{{},
                                           "conditional macro requires a test"};
        }
        children body;
        body.append_range(args | std::views::drop(1));
        return foundation::and_then(
            form("PROGN", std::move(body)), [&](int sequence) {
                return foundation::and_then(named("NIL"), [&](int nil) {
                    return conditional(*args.begin(),
                                       op == host_macro::when ? sequence : nil,
                                       op == host_macro::when ? nil : sequence);
                });
            });
    }
    if (args.empty()) {
        return named(op == host_macro::conjunction ? "T" : "NIL");
    }
    int const last = values[values.size() - 1];
    return foundation::fold_left_short(
        args | std::views::take(args.size() - 1) | std::views::reverse, last,
        [&](int tail, int test) -> foundation::result<int> {
            if (op == host_macro::disjunction) {
                return disjunction(test, tail);
            }
            return foundation::and_then(named("NIL"), [&](int nil) {
                return conditional(test, tail, nil);
            });
        });
}

// b2207604-9847-458a-983e-c339953cf6de end

// 31e62aa7-4da7-4c7b-9a99-1654be63728f
/// `(function name)`, for a builtin the expansions below call.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::function_named(
    std::string_view name) -> foundation::result<int> {
    return foundation::and_then(named(name), [&](int callee) {
        return form("FUNCTION", pack({callee}));
    });
}

/// `(multiple-value-bind (var...) form body...)` becomes
/// `(multiple-value-call (lambda (&optional var... &rest r) body...) form)`.
/// Missing values default to `nil` and extra ones go to a fresh `&rest`
/// variable, as CLHS MULTIPLE-VALUE-BIND requires. Declarations at the head
/// of the body become the lambda's, where they still apply to the variables.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::value_binding(
    children const &values) -> foundation::result<int> {
    if (values.size() < 3) {
        return foundation::parse_error{
            {}, "multiple-value-bind takes variables and a form"};
    }
    int const variables = values[1];
    auto const *name =
        out.is_leaf(variables)
            ? std::get_if<reader::datum_symbol>(&out.leaf(variables))
            : nullptr;
    auto const nil = symbols.find("NIL");
    bool const none = name != nullptr && nil && name->id == *nil;
    if (!none && (out.is_leaf(variables) ||
                  out.branch(variables).tag != reader::datum_branch::list)) {
        return foundation::parse_error{
            {}, "multiple-value-bind takes a list of variables"};
    }
    auto const names =
        none ? children{} : children{out.branch(variables).children};
    if (names.size() + 3 > children{}.capacity() ||
        values.size() > children{}.capacity()) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    }
    auto const rest = fresh("REST");
    if (!rest.has_value()) {
        return rest.error();
    }
    return foundation::and_then(named("&OPTIONAL"), [&](int optional) {
        return foundation::and_then(named("&REST"), [&](int tail) {
            return foundation::and_then(
                leaf(reader::datum_atom{reader::datum_symbol{rest.value()}}),
                [&](int ignored) {
                    auto parameters = pack({optional});
                    parameters.append_range(names);
                    parameters.push_back(tail);
                    parameters.push_back(ignored);
                    return foundation::and_then(
                        branch(reader::datum_branch::list,
                               std::move(parameters)),
                        [&](int lambda_list) {
                            auto lambda = pack({lambda_list});
                            lambda.append_range(values | std::views::drop(3));
                            return foundation::and_then(
                                form("LAMBDA", std::move(lambda)),
                                [&](int function) {
                                    return form("MULTIPLE-VALUE-CALL",
                                                pack({function, values[2]}));
                                });
                        });
                });
        });
    });
}

/// `(multiple-value-list form)` becomes `(multiple-value-call #'list form)`.
/// `(multiple-value-prog1 first form...)` becomes
/// `(multiple-value-call #'values first (progn form... (values)))`: the
/// later forms run after FIRST and contribute no values.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::value_forms(
    host_macro op, children const &values) -> foundation::result<int> {
    if (op == host_macro::value_list) {
        if (values.size() != 2) {
            return foundation::parse_error{
                {}, "multiple-value-list takes one form"};
        }
        return foundation::and_then(function_named("LIST"), [&](int list) {
            return form("MULTIPLE-VALUE-CALL", pack({list, values[1]}));
        });
    }
    if (values.size() < 2) {
        return foundation::parse_error{
            {}, "multiple-value-prog1 takes a first form"};
    }
    return foundation::and_then(form("VALUES", {}), [&](int none) {
        children later;
        later.append_range(values | std::views::drop(2));
        later.push_back(none);
        return foundation::and_then(
            form("PROGN", std::move(later)), [&](int sequence) {
                return foundation::and_then(
                    function_named("VALUES"), [&](int spread) {
                        return form("MULTIPLE-VALUE-CALL",
                                    pack({spread, values[1], sequence}));
                    });
            });
    });
}
// 31e62aa7-4da7-4c7b-9a99-1654be63728f end

namespace smd::cl::macroexpand::detail {

/// True if @p index is a proper list with at least one element.
template <class Tree>
[[nodiscard]] constexpr auto nonempty_list(Tree const &tree, int index)
    -> bool {
    return !tree.is_leaf(index) &&
           tree.branch(index).tag == reader::datum_branch::list &&
           !tree.branch(index).children.empty();
}

/// The symbol a leaf names, or the invalid id.
template <class Tree>
[[nodiscard]] constexpr auto symbol_at(Tree const &tree, int index)
    -> symbol::symbol_id {
    if (!tree.is_leaf(index)) {
        return {};
    }
    auto const *name = std::get_if<reader::datum_symbol>(&tree.leaf(index));
    return name ? name->id : symbol::symbol_id{};
}
} // namespace smd::cl::macroexpand::detail

// d182ea25-6742-4e63-896d-ab213da3c874
/// `(cond clause...)` becomes a chain of IF forms, last clause innermost.
/// A clause with forms tests and then runs them as a PROGN; a test-only
/// clause yields its test's value through the same single-evaluation
/// binding as OR.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::clauses(
    children const &values) -> foundation::result<int> {
    return foundation::and_then(named("NIL"), [&](int nil) {
        return foundation::fold_left_short(
            values | std::views::drop(1) | std::views::reverse, nil,
            [&](int tail, int clause) -> foundation::result<int> {
                if (!nonempty_list(out, clause)) {
                    return foundation::parse_error{
                        {}, "a cond clause must be a nonempty list"};
                }
                children const parts = out.branch(clause).children;
                if (parts.size() == 1) {
                    return disjunction(parts[0], tail);
                }
                children body;
                body.append_range(parts | std::views::drop(1));
                return foundation::and_then(
                    form("PROGN", std::move(body)), [&](int sequence) {
                        return conditional(parts[0], sequence, tail);
                    });
            });
    });
}

/// The test `(if (eql key 'k1) t (if (eql key 'k2) t ... nil))` for one
/// clause's key designator, which is a list of keys or a single atom.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::key_test(
    symbol::symbol_id key, int keys) -> foundation::result<int> {
    children designators;
    if (out.is_leaf(keys)) {
        designators.push_back(keys);
    } else if (out.branch(keys).tag == reader::datum_branch::list) {
        designators = out.branch(keys).children;
    } else {
        return foundation::parse_error{
            {}, "case keys must be a proper list or an atom"};
    }
    return foundation::and_then(named("NIL"), [&](int nil) {
        return foundation::fold_left_short(
            designators | std::views::reverse, nil,
            [&](int tail, int datum) -> foundation::result<int> {
                return foundation::and_then(
                    leaf(reader::datum_atom{reader::datum_symbol{key}}),
                    [&](int reference) {
                        return foundation::and_then(
                            branch(reader::datum_branch::quote, pack({datum})),
                            [&](int quoted) {
                                return foundation::and_then(
                                    form("EQL", pack({reference, quoted})),
                                    [&](int test) {
                                        return foundation::and_then(
                                            named("T"), [&](int yes) {
                                                return conditional(test, yes,
                                                                   tail);
                                            });
                                    });
                            });
                    });
            });
    });
}

/// `(case keyform clause...)` binds the key form's value to a fresh
/// variable once, then tests the clauses in order with EQL. A clause whose
/// designator is NIL or `()` never matches; T or OTHERWISE as the whole
/// designator marks the final otherwise clause.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::selection(
    children const &values) -> foundation::result<int> {
    if (values.size() < 2) {
        return foundation::parse_error{{}, "case requires a key form"};
    }
    auto const made = fresh("CASE-KEY");
    if (!made.has_value()) {
        return made.error();
    }
    auto const key = made.value();
    auto const otherwise_names =
        std::array{symbols.find("T"), symbols.find("OTHERWISE")};
    auto const nil_name = symbols.find("NIL");
    auto const clause_list = values | std::views::drop(2);
    int const last = static_cast<int>(clause_list.size()) - 1;
    auto const chain = foundation::and_then(named("NIL"), [&](int nil) {
        return foundation::fold_left_short(
            clause_list | std::views::enumerate | std::views::reverse, nil,
            [&](int tail, auto const &entry) -> foundation::result<int> {
                auto const [position, clause] = entry;
                if (!nonempty_list(out, clause)) {
                    return foundation::parse_error{
                        {}, "a case clause must be a nonempty list"};
                }
                children const parts = out.branch(clause).children;
                children body;
                body.append_range(parts | std::views::drop(1));
                auto const designator = symbol_at(out, parts[0]);
                bool const otherwise =
                    designator.valid() &&
                    std::ranges::any_of(otherwise_names, [&](auto const &n) {
                        return n && *n == designator;
                    });
                if (otherwise && position != last) {
                    return foundation::parse_error{
                        {}, "an otherwise clause must be the last case clause"};
                }
                bool const empty =
                    (nil_name && designator.valid() &&
                     designator == *nil_name) ||
                    (!out.is_leaf(parts[0]) &&
                     out.branch(parts[0]).tag == reader::datum_branch::list &&
                     out.branch(parts[0]).children.empty());
                if (empty) {
                    return foundation::result<int>{tail};
                }
                auto const sequence = form("PROGN", std::move(body));
                if (otherwise) {
                    return sequence;
                }
                return foundation::and_then(sequence, [&](int run) {
                    return foundation::and_then(
                        key_test(key, parts[0]),
                        [&](int test) { return conditional(test, run, tail); });
                });
            });
    });
    return foundation::and_then(chain, [&](int body) {
        return foundation::and_then(
            leaf(reader::datum_atom{reader::datum_symbol{key}}), [&](int name) {
                return foundation::and_then(
                    branch(reader::datum_branch::list, pack({name, values[1]})),
                    [&](int spec) {
                        return foundation::and_then(
                            branch(reader::datum_branch::list, pack({spec})),
                            [&](int bindings) {
                                return form("LET", pack({bindings, body}));
                            });
                    });
            });
    });
}
// d182ea25-6742-4e63-896d-ab213da3c874 end

// e3bf205e-849b-4d62-9206-91df14e5a9ec
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::backquote(builder<Tree, Symbols> &ctx, int root)
    -> foundation::result<int> {
    using tag = reader::datum_branch;
    using parts =
        foundation::static_vector<fragment,
                                  (typename Tree::child_list{}).capacity()>;
    auto source = ctx.out;
    source.set_root(root);
    auto const active = foundation::scan_down<bool>(
        source, [](Tree const &within, int index, bool const *parent) {
            if (index == within.root())
                return true;
            if (!parent || !*parent)
                return false;
            auto const p = within.link(index).parent;
            auto const kind = within.branch(p).tag;
            return kind != tag::unquote && kind != tag::unquote_splice;
        });
    auto const expression = [&](fragment part) -> foundation::result<int> {
        return part.evaluated ? foundation::result<int>{part.node}
                              : ctx.branch(tag::quote, ctx.pack({part.node}));
    };
    // Paramorphism: literal fragments retain their original syntax index.
    auto const result = foundation::para_short<fragment>(
        source,
        [&](Tree const &, int index,
            auto const &layer) -> foundation::result<fragment> {
            if (!active[index] || source.is_leaf(index))
                return fragment{index};
            auto const &branch = std::get<foundation::branch_f<
                tag, fragment, (typename Tree::child_list{}).capacity()>>(
                layer);
            if (branch.tag == tag::unquote ||
                branch.tag == tag::unquote_splice) {
                return fragment{branch.children[0].node, true,
                                branch.tag == tag::unquote_splice};
            }
            if (branch.tag == tag::vector) {
                return foundation::parse_error{
                    {}, "vector backquote templates are not yet executable"};
            }
            if (std::ranges::none_of(branch.children,
                                     [](fragment p) { return p.evaluated; })) {
                return fragment{index};
            }
            if constexpr ((typename Tree::child_list{}).capacity() < 3) {
                return foundation::parse_error{{},
                                               "macro expansion list too wide"};
            }
            parts elements = branch.children;
            if (branch.tag == tag::quote || branch.tag == tag::function) {
                if (elements.size() == elements.capacity())
                    return foundation::parse_error{
                        {}, "macro expansion list too wide"};
                auto const head =
                    ctx.named(branch.tag == tag::quote ? "QUOTE" : "FUNCTION");
                if (!head.has_value())
                    return head.error();
                elements = {};
                elements.push_back(fragment{head.value()});
                elements.append_range(branch.children);
            }
            bool const dotted = branch.tag == tag::dotted_list;
            auto const tail = dotted ? expression(elements[elements.size() - 1])
                                     : ctx.named("NIL");
            if (dotted && elements[elements.size() - 1].splice) {
                return foundation::parse_error{
                    {}, "comma-splicing is not a dotted tail"};
            }
            return foundation::and_then(tail, [&](int final) {
                return foundation::fmap(
                    [](int node) { return fragment{node, true}; },
                    foundation::fold_left_short(
                        elements |
                            std::views::take(elements.size() -
                                             (dotted ? 1 : 0)) |
                            std::views::reverse,
                        final, [&](int cdr, fragment car) {
                            return foundation::and_then(
                                expression(car), [&](int first) {
                                    return ctx.form(car.splice ? "APPEND"
                                                               : "CONS",
                                                    ctx.pack({first, cdr}));
                                });
                        }));
            });
        });
    return foundation::and_then(
        result, [&](fragment part) -> foundation::result<int> {
            if (part.splice)
                return foundation::parse_error{
                    {}, "comma-splicing requires a list element"};
            return expression(part);
        });
}

template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::normalize_backquotes(
    Tree const &source, Symbols &symbols, limits budget)
    -> foundation::result<Tree> {
    using tag = reader::datum_branch;
    builder<Tree, Symbols> ctx{{}, symbols, budget.rewrites};
    // Inner backquotes become source before the outer template quotes them.
    auto const root = foundation::cata_short<int>(
        source, [&](auto const &layer) -> foundation::result<int> {
            if (auto const *leaf = std::get_if<reader::datum_atom>(&layer))
                return ctx.leaf(*leaf);
            auto const &branch = std::get<typename Tree::branch_type>(layer);
            if (branch.tag != tag::backquote)
                return ctx.branch(branch.tag, branch.children);
            if (ctx.remaining-- <= 0)
                return foundation::parse_error{
                    {}, "macro expansion rewrite limit exceeded"};
            return backquote(ctx, branch.children[0]);
        });
    return foundation::fmap(
        [&](int index) {
            ctx.out.set_root(index);
            return source_order(ctx.out);
        },
        root);
}

// e3bf205e-849b-4d62-9206-91df14e5a9ec end

// 054fa156-1b86-4415-9fd3-bd406d7e7bf8
template <class Tree>
constexpr auto smd::cl::macroexpand::detail::source_order(Tree const &tree)
    -> Tree {
    foundation::static_vector<int, Tree{}.capacity()> sizes;
    (void)foundation::cata<int>(tree, [&](auto const &layer) {
        int const count =
            std::holds_alternative<typename Tree::leaf_type>(layer)
                ? 1
                : 1 + std::ranges::fold_left(
                          std::get<typename Tree::branch_type>(layer).children,
                          0, std::plus<>{});
        sizes.push_back(count);
        return count;
    });
    struct position {
        bool active = false;
        int offset = 0;
    };
    auto const positions = foundation::scan_down<position>(
        tree, [&](Tree const &within, int index, position const *parent) {
            if (index == within.root()) {
                return position{true, 0};
            }
            if (!parent || !parent->active) {
                return position{};
            }
            auto const link = within.link(index);
            auto const before =
                within.branch(link.parent).children |
                std::views::take(link.ordinal) |
                std::views::transform([&](int child) { return sizes[child]; });
            return position{
                true, parent->offset +
                          std::ranges::fold_left(before, 0, std::plus<>{})};
        });
    auto order = foundation::static_vector<int, Tree{}.capacity()>::filled(
        sizes[tree.root()], -1);
    auto mapping = foundation::static_vector<int, Tree{}.capacity()>::filled(
        tree.size(), -1);
    // Scatter: inherited ranks and old indices name the receiving slots.
    std::ranges::for_each(std::views::zip(positions, sizes) |
                              std::views::enumerate,
                          [&](auto const &entry) {
                              auto const &[index, pair] = entry;
                              auto const &[position, count] = pair;
                              if (position.active) {
                                  int const rank = position.offset + count - 1;
                                  order[rank] = index;
                                  mapping[index] = rank;
                              }
                          });
    auto nodes =
        order |
        std::views::transform([&](int index) -> typename Tree::node_type {
            auto node = tree.node(index);
            if (auto *branch = std::get_if<typename Tree::branch_type>(&node)) {
                std::ranges::transform(
                    branch->children, branch->children.begin(),
                    [&](int child) { return mapping[child]; });
            }
            return node;
        });
    return Tree::from_nodes(nodes, mapping[tree.root()]);
}

// 054fa156-1b86-4415-9fd3-bd406d7e7bf8 end

// fd714faf-0d6c-43e8-9936-d15b035255fc
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::guard_statement(
    builder<Tree, Symbols> &ctx, int node) -> foundation::result<int> {
    bool const atom = ctx.out.is_leaf(node) ||
                      (ctx.out.branch(node).tag == reader::datum_branch::list &&
                       ctx.out.branch(node).children.empty());
    return atom ? ctx.form("PROGN", ctx.pack({node}))
                : foundation::result<int>{node};
}
// fd714faf-0d6c-43e8-9936-d15b035255fc end

template <int OutputNodes, int InputNodes, int MaxList, class SymbolTable>
constexpr auto smd::cl::macroexpand::detail::expand_hosts(
    reader::datum_tree<InputNodes, MaxList> const &source, SymbolTable &symbols,
    limits budget)
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>> {
    using tree = reader::datum_tree<OutputNodes == 0 ? InputNodes : OutputNodes,
                                    MaxList>;
    if (source.root() < 0) {
        return foundation::parse_error{{}, "macro expansion requires a root"};
    }
    auto const plans = detail::roles(source, symbols);
    constexpr std::array names{"WHEN",
                               "UNLESS",
                               "AND",
                               "OR",
                               "COND",
                               "CASE",
                               "RETURN",
                               "MULTIPLE-VALUE-BIND",
                               "MULTIPLE-VALUE-LIST",
                               "MULTIPLE-VALUE-PROG1"};
    std::array<symbol::symbol_id, names.size()> hosts{};
    std::ranges::transform(names, hosts.begin(), [&](std::string_view name) {
        auto const found = symbols.find(name);
        return found ? *found : symbol::symbol_id{};
    });
    detail::builder<tree, SymbolTable> ctx{{}, symbols, budget.rewrites};
    // Paramorphism: operator position is syntax, read from the source node.
    auto const emitted = foundation::para_short<int>(
        source,
        [&](auto const &within, int index,
            auto const &layer) -> foundation::result<int> {
            if (auto const *leaf = std::get_if<reader::datum_atom>(&layer)) {
                return ctx.leaf(*leaf);
            }
            auto const &branch = std::get<typename tree::branch_type>(layer);
            if (branch.tag == reader::datum_branch::unquote ||
                branch.tag == reader::datum_branch::unquote_splice) {
                return foundation::parse_error{{}, "comma outside backquote"};
            }
            auto const id = detail::head_id(within, index);
            bool const statement = plans[index] == detail::role::statement;
            if ((statement || plans[index] == detail::role::expression) &&
                id.valid()) {
                auto const found = std::ranges::find(hosts, id);
                if (found != hosts.end()) {
                    auto const rewritten = ctx.rewrite(
                        static_cast<detail::host_macro>(found - hosts.begin()),
                        branch.children);
                    return statement
                               ? foundation::and_then(
                                     rewritten,
                                     [&](int node) {
                                         return guard_statement(ctx, node);
                                     })
                               : rewritten;
                }
            }
            return ctx.branch(branch.tag, branch.children);
        });
    return foundation::fmap(
        [&](int root) {
            ctx.out.set_root(root);
            return ctx.remaining == budget.rewrites
                       ? ctx.out
                       : detail::source_order(ctx.out);
        },
        emitted);
}

// 6a27d4f1-b760-48ad-baf7-a0c5afdec6f4
template <class Tree>
constexpr auto smd::cl::macroexpand::splice(Tree const &tree, int target,
                                            Tree const &replacement)
    -> foundation::result<spliced<Tree>> {
    auto const live = foundation::scan_down<bool>(
        tree, [&](Tree const &within, int index, bool const *parent) {
            return index == within.root() ||
                   (parent && *parent && within.link(index).parent != target);
        });
    spliced<Tree> result{};
    auto &out = result.tree;
    auto const full =
        foundation::parse_error{{}, "macro expansion output full"};
    auto const copy = [&]() -> foundation::result<int> {
        return foundation::cata_short<int>(
            replacement, [&](auto const &layer) -> foundation::result<int> {
                if (out.size() == out.capacity())
                    return full;
                if (auto const *leaf =
                        std::get_if<typename Tree::leaf_type>(&layer))
                    return out.add_leaf(*leaf);
                auto const &branch =
                    std::get<typename Tree::branch_type>(layer);
                return out.add_branch(branch.tag, branch.children);
            });
    };
    auto const emit = [&](int index,
                          auto const &layer) -> foundation::result<int> {
        if (!live[index])
            return -1;
        if (index == target)
            return copy();
        if (out.size() == out.capacity())
            return full;
        if (auto const *leaf = std::get_if<typename Tree::leaf_type>(&layer))
            return out.add_leaf(*leaf);
        auto const &branch = std::get<typename Tree::branch_type>(layer);
        return out.add_branch(branch.tag, branch.children);
    };
    // Paramorphism: the target is recognized by its own index. The scheme
    // visits in index order, so each result is appended at its own index.
    auto const root = foundation::para_short<int>(
        tree,
        [&](Tree const &, int index,
            auto const &layer) -> foundation::result<int> {
            return foundation::fmap(
                [&](int made) {
                    result.moved.push_back(made);
                    return made;
                },
                emit(index, layer));
        });
    return foundation::fmap(
        [&](int index) {
            out.set_root(index);
            return result;
        },
        root);
}

template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::next_macro_call(
    Tree const &tree, Symbols const &symbols) -> foundation::result<int> {
    auto const plans = roles(tree, symbols);
    auto const defmacro = symbols.find("DEFMACRO");
    auto const executable = [&](int index) {
        return index >= 0 &&
               (plans[index] == role::expression ||
                plans[index] == role::statement) &&
               head_id(tree, index).valid();
    };
    auto const is_call = [&](int index) {
        return executable(index) &&
               symbols.macro(head_id(tree, index)).has_value();
    };
    // Inherited: is some proper ancestor already a macro call?
    auto const covered = foundation::scan_down<bool>(
        tree, [&](Tree const &within, int index, bool const *parent) {
            if (index == within.root() || !parent)
                return false;
            return *parent || is_call(within.link(index).parent);
        });
    if (defmacro &&
        std::ranges::any_of(std::views::iota(0, tree.size()), [&](int index) {
            return executable(index) && !covered[index] &&
                   head_id(tree, index) == *defmacro;
        })) {
        return foundation::parse_error{
            {}, "defmacro is supported only as a top-level form"};
    }
    // Postorder places a whole left subtree before its right sibling, so the
    // smallest uncovered call is the leftmost outermost one.
    auto calls =
        std::views::iota(0, tree.size()) | std::views::filter([&](int index) {
            return is_call(index) && !covered[index];
        });
    return calls.empty() ? -1 : *calls.begin();
}
// 6a27d4f1-b760-48ad-baf7-a0c5afdec6f4 end

template <int OutputNodes, int InputNodes, int MaxList, class SymbolTable>
constexpr auto smd::cl::macroexpand::normalize(
    reader::datum_tree<InputNodes, MaxList> const &source, SymbolTable &symbols,
    limits budget)
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>> {
    using tree = reader::datum_tree<OutputNodes == 0 ? InputNodes : OutputNodes,
                                    MaxList>;
    if (source.root() < 0) {
        return foundation::parse_error{{}, "macro expansion requires a root"};
    }
    if (source.size() > tree{}.capacity())
        return foundation::parse_error{{}, "macro expansion output full"};
    auto const widened = tree::from_nodes(source.nodes(), source.root());
    bool const quoted =
        std::ranges::any_of(source.nodes(), [](auto const &node) {
            auto const *branch = std::get_if<
                typename reader::datum_tree<InputNodes, MaxList>::branch_type>(
                &node);
            return branch && branch->tag == reader::datum_branch::backquote;
        });
    return quoted ? detail::normalize_backquotes(widened, symbols, budget)
                  : foundation::result<tree>{widened};
}

template <int OutputNodes, int InputNodes, int MaxList, class SymbolTable>
constexpr auto smd::cl::macroexpand::expand(
    reader::datum_tree<InputNodes, MaxList> const &source, SymbolTable &symbols,
    limits budget)
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>> {
    using tree = reader::datum_tree<OutputNodes == 0 ? InputNodes : OutputNodes,
                                    MaxList>;
    return expand_with<OutputNodes>(
        source, symbols,
        [](tree const &) -> foundation::result<tree> {
            return foundation::parse_error{{},
                                           "macro call requires an evaluator"};
        },
        budget);
}

// 68d06a55-5bb9-40ad-b5ee-f284dc150c2f
template <int OutputNodes, int InputNodes, int MaxList, class SymbolTable,
          class Expander>
constexpr auto smd::cl::macroexpand::expand_with(
    reader::datum_tree<InputNodes, MaxList> const &source, SymbolTable &symbols,
    Expander &&call_macro, limits budget)
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>> {
    using tree = reader::datum_tree<OutputNodes == 0 ? InputNodes : OutputNodes,
                                    MaxList>;
    if (source.root() < 0) {
        return foundation::parse_error{{}, "macro expansion requires a root"};
    }
    auto const normalized = normalize<OutputNodes>(source, symbols, budget);
    if (!normalized.has_value())
        return normalized.error();
    int const count =
        std::ranges::count_if(source.nodes(), [](auto const &node) {
            auto const *branch = std::get_if<
                typename reader::datum_tree<InputNodes, MaxList>::branch_type>(
                &node);
            return branch && branch->tag == reader::datum_branch::backquote;
        });
    struct state {
        tree form;
        int remaining;
        std::optional<foundation::parse_error> failure;
    };
    state current{normalized.value(), budget.rewrites - count, {}};
    auto const fail = [](state &st, foundation::parse_error error) {
        st.failure = std::move(error);
        return foundation::step_status::done;
    };
    // An unfold over successive programs: each step expands one call.
    auto const finished =
        foundation::trampoline(current, budget.rewrites + 2, [&](state &st) {
            auto const next = detail::next_macro_call(st.form, symbols);
            if (!next.has_value())
                return fail(st, next.error());
            if (next.value() < 0)
                return foundation::step_status::done;
            if (st.remaining-- <= 0)
                return fail(
                    st, foundation::parse_error{{},
                                                "macro expansion rewrite limit "
                                                "exceeded"});
            auto call = st.form;
            call.set_root(next.value());
            auto const expansion = foundation::and_then(
                std::invoke(call_macro, std::as_const(call)),
                [&](tree const &replacement)
                    -> foundation::result<spliced<tree>> {
                    bool const statement =
                        detail::roles(st.form, symbols)[next.value()] ==
                        detail::role::statement;
                    if (!statement) {
                        return splice(st.form, next.value(), replacement);
                    }
                    detail::builder<tree, SymbolTable> ctx{replacement, symbols,
                                                           0};
                    return foundation::and_then(
                        detail::guard_statement(ctx, replacement.root()),
                        [&](int guarded) {
                            ctx.out.set_root(guarded);
                            return splice(st.form, next.value(),
                                          detail::source_order(ctx.out));
                        });
                });
            if (!expansion.has_value())
                return fail(st, expansion.error());
            st.form = expansion.value().tree;
            return foundation::step_status::running;
        });
    if (current.failure)
        return *current.failure;
    if (!finished.has_value())
        return foundation::parse_error{
            {}, "macro expansion rewrite limit exceeded"};
    return detail::expand_hosts<0>(current.form, symbols,
                                   {.rewrites = current.remaining});
}
// 68d06a55-5bb9-40ad-b5ee-f284dc150c2f end

#endif
