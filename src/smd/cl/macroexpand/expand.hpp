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

/// Lowers FLET and LABELS onto LET and FUNCALL, after every macro has been
/// expanded.
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto local_functions(Tree const &source,
                                             Symbols &symbols)
    -> foundation::result<Tree>;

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
    value_binding,  ///< MULTIPLE-VALUE-BIND.
    value_list,     ///< MULTIPLE-VALUE-LIST.
    value_prog1,    ///< MULTIPLE-VALUE-PROG1.
    handler_bind,   ///< HANDLER-BIND.
    handler_case,   ///< HANDLER-CASE.
    ignore_errors,  ///< IGNORE-ERRORS.
    restart_bind,   ///< RESTART-BIND.
    restart_case,   ///< RESTART-CASE.
    simple_restart, ///< WITH-SIMPLE-RESTART.
    places,         ///< SETF.
    increment,      ///< INCF.
    decrement,      ///< DECF.
    push,           ///< PUSH.
    pop,            ///< POP.
    parallel_set,   ///< PSETF.
    rotate,         ///< ROTATEF.
    shift,          ///< SHIFTF.
    push_new,       ///< PUSHNEW.
    output_string,  ///< WITH-OUTPUT-TO-STRING.
    times,          ///< DOTIMES.
    each,           ///< DOLIST.
    iterate,        ///< DO.
    iterate_star,   ///< DO*.
    forever         ///< LOOP, the simple form.
};

/// How a place on a list or a sequence stores an object.
enum class place_kind {
    first,  ///< RPLACA of the cell, then CAR.
    rest,   ///< RPLACD of the cell, then CDR.
    nth,    ///< RPLACA of the NTHCDR, then CAR.
    builtin ///< A store builtin taking the arguments and the object.
};

/// A place written as a form: its operator, and how it stores.
struct place_form {
    std::string_view name;
    place_kind how;
    int arguments;
    int ordinal = 0; ///< Which element FIRST to TENTH names.
    std::string_view store = {};
};

/// The forms that are places (DIV-0044).
inline constexpr std::array<place_form, 19> place_forms{{
    {"CAR", place_kind::first, 1},
    {"CDR", place_kind::rest, 1},
    {"REST", place_kind::rest, 1},
    {"FIRST", place_kind::first, 1},
    {"SECOND", place_kind::first, 1, 1},
    {"THIRD", place_kind::first, 1, 2},
    {"FOURTH", place_kind::first, 1, 3},
    {"FIFTH", place_kind::first, 1, 4},
    {"SIXTH", place_kind::first, 1, 5},
    {"SEVENTH", place_kind::first, 1, 6},
    {"EIGHTH", place_kind::first, 1, 7},
    {"NINTH", place_kind::first, 1, 8},
    {"TENTH", place_kind::first, 1, 9},
    {"NTH", place_kind::nth, 2},
    {"ELT", place_kind::builtin, 2, 0, "%SET-ELT"},
    {"SVREF", place_kind::builtin, 2, 0, "%SET-SVREF"},
    {"AREF", place_kind::builtin, 2, 0, "%SET-AREF"},
    {"CHAR", place_kind::builtin, 2, 0, "%SET-CHAR"},
    {"SCHAR", place_kind::builtin, 2, 0, "%SET-CHAR"},
}};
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
    multiple_value_bind,
    handler_bind,
    handler_case,
    restart_bind,
    restart_case,
    with_simple_restart,
    flet,
    labels,
    dotimes,
    dolist,
    do_,
    do_star,
    loop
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
    statement,      ///< An expression that must not become an atom: see
                    ///< @ref guard_statement.
    handler_clause, ///< `(type lambda-list form...)` of HANDLER-CASE, or
                    ///< `(name lambda-list option... form...)` of RESTART-CASE.
    iteration_spec, ///< `(variable form...)` of DOTIMES, DOLIST or DO.
    iteration_list, ///< DO's list of variable specifications.
    local_functions, ///< The definitions of FLET or LABELS.
    local_function   ///< `(name lambda-list form...)` of FLET or LABELS.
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
    [[nodiscard]] constexpr auto symbol_node(symbol::symbol_id id)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto bind_cluster(std::string_view builtin,
                                              children items, children body)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto cluster_bind(std::string_view builtin,
                                              children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto handler_lambda(symbol::symbol_id condition,
                                                symbol::symbol_id tag)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto clause_exit(symbol::symbol_id block,
                                             symbol::symbol_id condition,
                                             int clause)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto handler_case(int protected_form,
                                              children const &clauses)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto handler_case_core(int protected_form,
                                                   children const &clauses)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto ignore_errors(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto restart_lambda(symbol::symbol_id arguments,
                                                symbol::symbol_id tag)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto restart_exit(symbol::symbol_id block,
                                              symbol::symbol_id arguments,
                                              int clause)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto restart_case(int protected_form,
                                              children const &clauses)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto with_simple_restart(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto output_string(children const &values)
        -> foundation::result<int>;

    /// One variable of an iteration: its initial form and its step form,
    /// each -1 when there is none.
    struct loop_variable {
        symbol::symbol_id name{};
        int init = -1;
        int step = -1;
    };
    using loop_variables =
        foundation::static_vector<loop_variable, children{}.capacity()>;
    [[nodiscard]] constexpr auto
    iteration(bool sequential, loop_variables const &variables, int test,
              children const &results, children const &body)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto steps(bool sequential,
                                       loop_variables const &variables)
        -> foundation::result<children>;
    [[nodiscard]] constexpr auto jump(symbol::symbol_id tag)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto times(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto each(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto iterate(bool sequential,
                                         children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto forever(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto setf(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto store(int place, int object)
        -> foundation::result<int>;

    /// A place whose arguments are bound to fresh temporaries, so it can
    /// be read and then stored without evaluating them again.
    struct place_access {
        std::optional<place_form> shape; ///< Empty for a variable.
        /// The variable, or the temporary holding each argument.
        foundation::static_vector<symbol::symbol_id, 2> names{};
        children bindings{}; ///< `(temporary argument)` for each argument.
    };
    [[nodiscard]] constexpr auto shape_of(int place)
        -> foundation::result<std::optional<place_form>>;
    [[nodiscard]] constexpr auto
    store_form(std::optional<place_form> const &shape, children operands,
               int object) -> foundation::result<int>;
    [[nodiscard]] constexpr auto access(int place)
        -> foundation::result<place_access>;
    [[nodiscard]] constexpr auto uses(place_access const &place)
        -> foundation::result<children>;
    [[nodiscard]] constexpr auto reading(place_access const &place)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto storing(place_access const &place, int object)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto binding(symbol::symbol_id name, int value)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto sequential(children const &bindings,
                                            children const &body)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto
    nested(foundation::static_vector<children, children{}.capacity()> const
               &groups,
           children const &body) -> foundation::result<int>;
    [[nodiscard]] constexpr auto modify(host_macro op, children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto push(host_macro op, children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto pop(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto parallel_set(children const &values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto exchange(host_macro op, children const &values)
        -> foundation::result<int>;

    using names_list =
        foundation::static_vector<symbol::symbol_id, children{}.capacity()>;
    /// The places of a PSETF, ROTATEF, SHIFTF or POP, in order: each one's
    /// access, the LET* bindings of its group, and the temporary its group
    /// binds last.
    struct planned_places {
        foundation::static_vector<children, children{}.capacity()> groups{};
        foundation::static_vector<place_access, children{}.capacity()> places{};
        names_list names{};
    };
    [[nodiscard]] constexpr auto plan(planned_places made, int place,
                                      int object, std::string_view temporary)
        -> foundation::result<planned_places>;
    [[nodiscard]] constexpr auto stores(planned_places const &made,
                                        names_list const &sources)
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
                               "MULTIPLE-VALUE-BIND",
                               "HANDLER-BIND",
                               "HANDLER-CASE",
                               "RESTART-BIND",
                               "RESTART-CASE",
                               "WITH-SIMPLE-RESTART",
                               "FLET",
                               "LABELS",
                               "DOTIMES",
                               "DOLIST",
                               "DO",
                               "DO*",
                               "LOOP"};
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
        if (*parent == role::handler_clause) {
            return link.ordinal < 2 ? role::opaque : role::expression;
        }
        if (*parent == role::iteration_spec) {
            return link.ordinal == 0 ? role::opaque : role::expression;
        }
        if (*parent == role::iteration_list) {
            return within.is_leaf(index) ? role::opaque : role::iteration_spec;
        }
        if (*parent == role::local_functions) {
            return role::local_function;
        }
        if (*parent == role::local_function) {
            return link.ordinal == 0   ? role::opaque
                   : link.ordinal == 1 ? role::lambda_list
                                       : role::expression;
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
        if (named(p, syntax::handler_bind) || named(p, syntax::restart_bind)) {
            return link.ordinal == 1 ? role::binding_list : role::expression;
        }
        if (named(p, syntax::handler_case) || named(p, syntax::restart_case)) {
            return link.ordinal == 1 ? role::expression : role::handler_clause;
        }
        if (named(p, syntax::with_simple_restart)) {
            return link.ordinal == 1 ? role::opaque : role::expression;
        }
        if (named(p, syntax::tagbody)) {
            return within.is_leaf(index) ? role::opaque : role::statement;
        }
        if (named(p, syntax::flet) || named(p, syntax::labels)) {
            return link.ordinal == 1 ? role::local_functions : role::expression;
        }
        // An iteration's body is an implicit TAGBODY: an atom is a tag.
        auto const body = [&] {
            return within.is_leaf(index) ? role::opaque : role::statement;
        };
        if (named(p, syntax::dotimes) || named(p, syntax::dolist)) {
            return link.ordinal == 1 ? role::iteration_spec : body();
        }
        if (named(p, syntax::do_) || named(p, syntax::do_star)) {
            return link.ordinal == 1   ? role::iteration_list
                   : link.ordinal == 2 ? role::clause
                                       : body();
        }
        if (named(p, syntax::loop)) {
            return body();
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
    if (op == host_macro::handler_bind) {
        return cluster_bind("%HANDLER-BIND", values);
    }
    if (op == host_macro::restart_bind) {
        return cluster_bind("%RESTART-BIND", values);
    }
    if (op == host_macro::restart_case) {
        if (values.size() < 2) {
            return foundation::parse_error{{}, "restart-case takes a form"};
        }
        children clauses;
        clauses.append_range(values | std::views::drop(2));
        return restart_case(values[1], clauses);
    }
    if (op == host_macro::simple_restart) {
        return with_simple_restart(values);
    }
    if (op == host_macro::output_string) {
        return output_string(values);
    }
    if (op == host_macro::times) {
        return times(values);
    }
    if (op == host_macro::each) {
        return each(values);
    }
    if (op == host_macro::iterate || op == host_macro::iterate_star) {
        return iterate(op == host_macro::iterate_star, values);
    }
    if (op == host_macro::forever) {
        return forever(values);
    }
    if (op == host_macro::places) {
        return setf(values);
    }
    if (op == host_macro::increment || op == host_macro::decrement) {
        return modify(op, values);
    }
    if (op == host_macro::push || op == host_macro::push_new) {
        return push(op, values);
    }
    if (op == host_macro::pop) {
        return pop(values);
    }
    if (op == host_macro::parallel_set) {
        return parallel_set(values);
    }
    if (op == host_macro::rotate || op == host_macro::shift) {
        return exchange(op, values);
    }
    if (op == host_macro::handler_case) {
        if (values.size() < 2) {
            return foundation::parse_error{{}, "handler-case takes a form"};
        }
        children clauses;
        clauses.append_range(values | std::views::drop(2));
        return handler_case(values[1], clauses);
    }
    if (op == host_macro::ignore_errors) {
        return ignore_errors(values);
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
            // A vector template builds the list of its elements as a list
            // template does, and hands it to VECTOR.
            auto const as_vector = [&](int list) -> foundation::result<int> {
                if (branch.tag != tag::vector) {
                    return list;
                }
                return foundation::and_then(ctx.named("VECTOR"), [&](int name) {
                    return foundation::and_then(
                        ctx.branch(tag::function, ctx.pack({name})),
                        [&](int function) {
                            return ctx.form("APPLY",
                                            ctx.pack({function, list}));
                        });
                });
            };
            return foundation::and_then(tail, [&](int final) {
                return foundation::fmap(
                    [](int node) { return fragment{node, true}; },
                    foundation::and_then(
                        foundation::fold_left_short(
                            elements |
                                std::views::take(elements.size() -
                                                 (dotted ? 1 : 0)) |
                                std::views::reverse,
                            final,
                            [&](int cdr, fragment car) {
                                return foundation::and_then(
                                    expression(car), [&](int first) {
                                        return ctx.form(car.splice ? "APPEND"
                                                                   : "CONS",
                                                        ctx.pack({first, cdr}));
                                    });
                            }),
                        as_vector));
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

// cd7b70a2-57dd-4fcf-904f-16484da00b12
/// A leaf naming @p id, which may be uninterned.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::symbol_node(
    symbol::symbol_id id) -> foundation::result<int> {
    return leaf(reader::datum_atom{reader::datum_symbol{id}});
}

/// `(builtin (list item...) (lambda () . body))`: @p items alternate
/// quoted names and function forms, and @p body is the thunk's body. The
/// builtin is `%handler-bind` or `%restart-bind`.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::bind_cluster(
    std::string_view builtin, children items, children body)
    -> foundation::result<int> {
    return foundation::and_then(
        form("LIST", std::move(items)), [&](int cluster) {
            return foundation::and_then(named("NIL"), [&](int none) {
                auto lambda = pack({none});
                lambda.append_range(body);
                return foundation::and_then(
                    form("LAMBDA", std::move(lambda)), [&](int thunk) {
                        return form(builtin, pack({cluster, thunk}));
                    });
            });
        });
}

/// `(handler-bind ((type handler)...) form...)` becomes
/// `(%handler-bind (list 'type handler ...) (lambda () form...))`, and
/// `(restart-bind ((name function)...) form...)` becomes the same with
/// `%restart-bind`, as @p builtin says.
/// The function forms are evaluated in order, and the cluster is established
/// around the body by the builtin, which owns the frame that delimits it.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::cluster_bind(
    std::string_view builtin, children const &values)
    -> foundation::result<int> {
    if (values.size() < 2) {
        return foundation::parse_error{{}, "a binding form takes bindings"};
    }
    int const bindings = values[1];
    auto const nil = symbols.find("NIL");
    bool const none = nil && symbol_at(out, bindings) == *nil;
    if (!none && (out.is_leaf(bindings) ||
                  out.branch(bindings).tag != reader::datum_branch::list)) {
        return foundation::parse_error{
            {}, "a binding form takes a list of bindings"};
    }
    auto const each =
        none ? children{} : children{out.branch(bindings).children};
    auto const items = foundation::fold_left_short(
        each, children{},
        [&](children made, int binding) -> foundation::result<children> {
            if (!nonempty_list(out, binding) ||
                out.branch(binding).children.size() != 2 ||
                !symbol_at(out, out.branch(binding).children[0]).valid()) {
                return foundation::parse_error{{},
                                               "a binding is (name function)"};
            }
            if (made.size() + 2 >= made.capacity()) {
                return foundation::parse_error{{},
                                               "macro expansion list too wide"};
            }
            auto const &pair = out.branch(binding).children;
            int const handler = pair[1];
            return foundation::fmap(
                [&made, handler](int type) {
                    made.push_back(type);
                    made.push_back(handler);
                    return made;
                },
                form("QUOTE", pack({pair[0]})));
        });
    if (values.size() > children{}.capacity() - 1) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    }
    return foundation::and_then(items, [&](children const &cluster) {
        children body;
        body.append_range(values | std::views::drop(2));
        return bind_cluster(builtin, cluster, std::move(body));
    });
}

/// `(lambda (#:c) (setq condition #:c) (go tag))`: a HANDLER-CASE clause's
/// handler, which records the condition and transfers to the clause.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::handler_lambda(
    symbol::symbol_id condition, symbol::symbol_id tag)
    -> foundation::result<int> {
    auto const argument = fresh("SIGNALED");
    if (!argument.has_value()) {
        return argument.error();
    }
    auto const assigned =
        foundation::and_then(symbol_node(condition), [&](int target) {
            return foundation::and_then(
                symbol_node(argument.value()),
                [&](int from) { return form("SETQ", pack({target, from})); });
        });
    return foundation::and_then(assigned, [&](int setq) {
        return foundation::and_then(
            symbol_node(argument.value()), [&](int parameter) {
                return foundation::and_then(
                    branch(reader::datum_branch::list, pack({parameter})),
                    [&](int parameters) {
                        return foundation::and_then(
                            foundation::and_then(symbol_node(tag),
                                                 [&](int label) {
                                                     return form("GO",
                                                                 pack({label}));
                                                 }),
                            [&](int transfer) {
                                return form("LAMBDA",
                                            pack({parameters, setq, transfer}));
                            });
                    });
            });
    });
}

/// `(return-from block (let ((var condition)) form...))`, or with no
/// variable `(return-from block (let () form...))`: a clause's body, run
/// after the transfer, with its variable bound to the condition.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::clause_exit(
    symbol::symbol_id block, symbol::symbol_id condition, int clause)
    -> foundation::result<int> {
    auto const &parts = out.branch(clause).children;
    int const lambda_list = parts[1];
    auto const variables = out.is_leaf(lambda_list)
                               ? children{}
                               : children{out.branch(lambda_list).children};
    auto const bindings = [&]() -> foundation::result<int> {
        if (variables.empty()) {
            return named("NIL");
        }
        return foundation::and_then(symbol_node(condition), [&](int from) {
            return foundation::and_then(
                branch(reader::datum_branch::list, pack({variables[0], from})),
                [&](int binding) {
                    return branch(reader::datum_branch::list, pack({binding}));
                });
        });
    }();
    return foundation::and_then(bindings, [&](int binding_list) {
        auto let = pack({binding_list});
        let.append_range(parts | std::views::drop(2));
        return foundation::and_then(form("LET", std::move(let)), [&](int body) {
            return foundation::and_then(symbol_node(block), [&](int name) {
                return form("RETURN-FROM", pack({name, body}));
            });
        });
    });
}

/// `(handler-case form clause...)` without a `:no-error` clause becomes
///
///     (block #:b
///       (let ((#:c nil))
///         (tagbody
///           (return-from #:b (%handler-bind (list 'type handler ...)
///                                           (lambda () form)))
///           #:tag (return-from #:b (let ((var #:c)) clause-form...))
///           ...)))
///
/// Each handler stores the condition and transfers to its clause's tag, so
/// the stack unwinds before the clause runs, as CLHS HANDLER-CASE requires.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::handler_case_core(
    int protected_form, children const &clauses) -> foundation::result<int> {
    auto const block = fresh("HANDLER-CASE");
    auto const condition = fresh("CONDITION");
    if (!block.has_value()) {
        return block.error();
    }
    if (!condition.has_value()) {
        return condition.error();
    }
    struct arms {
        children items;
        children statements;
    };
    auto const built = foundation::fold_left_short(
        clauses, arms{},
        [&](arms made, int clause) -> foundation::result<arms> {
            if (made.items.size() + 3 >= made.items.capacity() ||
                made.statements.size() + 4 >= made.statements.capacity()) {
                return foundation::parse_error{{},
                                               "macro expansion list too wide"};
            }
            auto const tag = fresh("CLAUSE");
            if (!tag.has_value()) {
                return tag.error();
            }
            int const type = out.branch(clause).children[0];
            return foundation::and_then(
                form("QUOTE", pack({type})), [&](int quoted) {
                    return foundation::and_then(
                        handler_lambda(condition.value(), tag.value()),
                        [&](int handler) {
                            return foundation::and_then(
                                symbol_node(tag.value()), [&](int label) {
                                    return foundation::fmap(
                                        [&](int exit) {
                                            made.items.push_back(quoted);
                                            made.items.push_back(handler);
                                            made.statements.push_back(label);
                                            made.statements.push_back(exit);
                                            return made;
                                        },
                                        clause_exit(block.value(),
                                                    condition.value(), clause));
                                });
                        });
                });
        });
    return foundation::and_then(built, [&](arms const &made) {
        auto const established = foundation::and_then(
            bind_cluster("%HANDLER-BIND", made.items, pack({protected_form})),
            [&](int bound) {
                return foundation::and_then(
                    symbol_node(block.value()), [&](int name) {
                        return form("RETURN-FROM", pack({name, bound}));
                    });
            });
        return foundation::and_then(established, [&](int first) {
            auto statements = pack({first});
            statements.append_range(made.statements);
            return foundation::and_then(
                form("TAGBODY", std::move(statements)), [&](int body) {
                    return foundation::and_then(
                        foundation::and_then(
                            symbol_node(condition.value()),
                            [&](int variable) {
                                return foundation::and_then(
                                    named("NIL"), [&](int none) {
                                        return branch(
                                            reader::datum_branch::list,
                                            pack({variable, none}));
                                    });
                            }),
                        [&](int binding) {
                            return foundation::and_then(
                                branch(reader::datum_branch::list,
                                       pack({binding})),
                                [&](int bindings) {
                                    return foundation::and_then(
                                        form("LET", pack({bindings, body})),
                                        [&](int scope) {
                                            return foundation::and_then(
                                                symbol_node(block.value()),
                                                [&](int name) {
                                                    return form(
                                                        "BLOCK",
                                                        pack({name, scope}));
                                                });
                                        });
                                });
                        });
                });
        });
    });
}

/// `(handler-case form clause...)`. Each clause is
/// `(type ([var]) form...)`; a last clause `(:no-error lambda-list form...)`
/// makes the expansion
///
///     (block #:e
///       (multiple-value-call (lambda lambda-list form...)
///         (block #:n
///           (return-from #:e (handler-case (return-from #:n form)
///                              clause...)))))
///
/// so the no-error clause receives every value of a form that returns.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::handler_case(
    int protected_form, children const &clauses) -> foundation::result<int> {
    auto const no_error = symbols.find(":NO-ERROR");
    auto const is_no_error = [&](int clause) {
        int const head = out.branch(clause).children[0];
        auto const *keyword =
            out.is_leaf(head)
                ? std::get_if<reader::datum_keyword>(&out.leaf(head))
                : nullptr;
        return keyword != nullptr && no_error && keyword->id == *no_error;
    };
    auto const nil = symbols.find("NIL");
    bool const well_formed = std::ranges::all_of(clauses, [&](int clause) {
        if (!nonempty_list(out, clause) ||
            out.branch(clause).children.size() < 2) {
            return false;
        }
        int const lambda_list = out.branch(clause).children[1];
        // `()` reads as an empty list, and `nil` as the symbol.
        bool const empty =
            (nil && symbol_at(out, lambda_list) == *nil) ||
            (!out.is_leaf(lambda_list) &&
             out.branch(lambda_list).tag == reader::datum_branch::list &&
             out.branch(lambda_list).children.empty());
        if (is_no_error(clause)) {
            return empty || nonempty_list(out, lambda_list);
        }
        return symbol_at(out, out.branch(clause).children[0]).valid() &&
               (empty ||
                (nonempty_list(out, lambda_list) &&
                 out.branch(lambda_list).children.size() == 1 &&
                 symbol_at(out, out.branch(lambda_list).children[0]).valid()));
    });
    auto const misplaced = std::ranges::find_if(clauses, is_no_error);
    if (!well_formed ||
        (misplaced != clauses.end() && misplaced + 1 != clauses.end())) {
        return foundation::parse_error{
            {}, "handler-case clauses are (type ([var]) form...)"};
    }
    if (misplaced == clauses.end()) {
        return handler_case_core(protected_form, clauses);
    }
    auto const outer = fresh("HANDLER-CASE");
    auto const normal = fresh("NO-ERROR");
    if (!outer.has_value()) {
        return outer.error();
    }
    if (!normal.has_value()) {
        return normal.error();
    }
    children others;
    others.append_range(clauses | std::views::take(clauses.size() - 1));
    int const last = clauses[clauses.size() - 1];
    auto const leave = [&](symbol::symbol_id target, int result) {
        return foundation::and_then(symbol_node(target), [&](int name) {
            return form("RETURN-FROM", pack({name, result}));
        });
    };
    auto const guarded = foundation::and_then(
        leave(normal.value(), protected_form),
        [&](int exiting) { return handler_case_core(exiting, others); });
    auto const inner = foundation::and_then(guarded, [&](int handled) {
        return foundation::and_then(
            leave(outer.value(), handled), [&](int returned) {
                return foundation::and_then(
                    symbol_node(normal.value()), [&](int name) {
                        return form("BLOCK", pack({name, returned}));
                    });
            });
    });
    return foundation::and_then(inner, [&](int values) {
        children lambda;
        lambda.append_range(out.branch(last).children | std::views::drop(1));
        return foundation::and_then(
            form("LAMBDA", std::move(lambda)), [&](int function) {
                return foundation::and_then(
                    form("MULTIPLE-VALUE-CALL", pack({function, values})),
                    [&](int call) {
                        return foundation::and_then(
                            symbol_node(outer.value()), [&](int name) {
                                return form("BLOCK", pack({name, call}));
                            });
                    });
            });
    });
}

/// `(ignore-errors form...)` becomes
/// `(handler-case (progn form...) (error (#:c) (values nil #:c)))`.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::ignore_errors(
    children const &values) -> foundation::result<int> {
    auto const condition = fresh("CONDITION");
    if (!condition.has_value()) {
        return condition.error();
    }
    children body;
    body.append_range(values | std::views::drop(1));
    auto const returned = foundation::and_then(named("NIL"), [&](int none) {
        return foundation::and_then(
            symbol_node(condition.value()),
            [&](int found) { return form("VALUES", pack({none, found})); });
    });
    auto const clause = foundation::and_then(returned, [&](int result) {
        return foundation::and_then(
            symbol_node(condition.value()), [&](int variable) {
                return foundation::and_then(
                    branch(reader::datum_branch::list, pack({variable})),
                    [&](int lambda_list) {
                        return foundation::and_then(
                            named("ERROR"), [&](int type) {
                                return branch(
                                    reader::datum_branch::list,
                                    pack({type, lambda_list, result}));
                            });
                    });
            });
    });
    return foundation::and_then(clause, [&](int handled) {
        return foundation::and_then(
            form("PROGN", std::move(body)), [&](int sequence) {
                return handler_case(sequence, pack({handled}));
            });
    });
}
// cd7b70a2-57dd-4fcf-904f-16484da00b12 end

// d6224306-79ce-4336-9790-cff4d33be2b5
/// `(lambda (&rest #:a) (setq arguments #:a) (go tag))`: a RESTART-CASE
/// clause's restart function, which records its arguments and transfers to
/// the clause.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::restart_lambda(
    symbol::symbol_id arguments, symbol::symbol_id tag)
    -> foundation::result<int> {
    auto const received = fresh("ARGUMENTS");
    if (!received.has_value()) {
        return received.error();
    }
    auto const assigned =
        foundation::and_then(symbol_node(arguments), [&](int target) {
            return foundation::and_then(
                symbol_node(received.value()),
                [&](int from) { return form("SETQ", pack({target, from})); });
        });
    auto const parameters = foundation::and_then(named("&REST"), [&](int rest) {
        return foundation::and_then(
            symbol_node(received.value()), [&](int parameter) {
                return branch(reader::datum_branch::list,
                              pack({rest, parameter}));
            });
    });
    auto const transfer = foundation::and_then(
        symbol_node(tag), [&](int label) { return form("GO", pack({label})); });
    return foundation::and_then(parameters, [&](int lambda_list) {
        return foundation::and_then(assigned, [&](int setq) {
            return foundation::and_then(transfer, [&](int go) {
                return form("LAMBDA", pack({lambda_list, setq, go}));
            });
        });
    });
}

/// `(return-from block (apply (lambda lambda-list form...) arguments))`: a
/// RESTART-CASE clause's body, run after the transfer with the restart's
/// arguments. The clause's leading options, such as `:report`, are skipped.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::restart_exit(
    symbol::symbol_id block, symbol::symbol_id arguments, int clause)
    -> foundation::result<int> {
    auto const &parts = out.branch(clause).children;
    int const count = static_cast<int>(parts.size());
    // Options come in keyword-value pairs before the first form.
    auto const is_option = [&](int at) {
        return at + 1 < count && out.is_leaf(parts[at]) &&
               std::holds_alternative<reader::datum_keyword>(
                   out.leaf(parts[at]));
    };
    auto const starts = std::views::iota(2, count) | std::views::stride(2);
    auto const first_form = std::ranges::find_if_not(starts, is_option);
    int const body =
        first_form == std::ranges::end(starts) ? count : *first_form;
    children lambda = pack({parts[1]});
    lambda.append_range(parts | std::views::drop(body));
    return foundation::and_then(
        form("LAMBDA", std::move(lambda)), [&](int function) {
            return foundation::and_then(
                symbol_node(arguments), [&](int received) {
                    return foundation::and_then(
                        form("APPLY", pack({function, received})),
                        [&](int applied) {
                            return foundation::and_then(
                                symbol_node(block), [&](int name) {
                                    return form("RETURN-FROM",
                                                pack({name, applied}));
                                });
                        });
                });
        });
}

/// `(restart-case form clause...)`, each clause
/// `(name lambda-list [:report r] [:interactive i] form...)`, becomes
///
///     (block #:b
///       (let ((#:a nil))
///         (tagbody
///           (return-from #:b (%restart-bind (list 'name restart ...)
///                                           (lambda () form)))
///           #:tag (return-from #:b (apply (lambda lambda-list form...) #:a))
///           ...)))
///
/// Each restart records its arguments and transfers to its clause's tag, so
/// the stack unwinds before the clause runs, as CLHS RESTART-CASE requires.
/// A `:test` option is diagnosed: every restart is visible to every
/// condition.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::restart_case(
    int protected_form, children const &clauses) -> foundation::result<int> {
    auto const nil = symbols.find("NIL");
    auto const test = symbols.find(":TEST");
    bool const well_formed = std::ranges::all_of(clauses, [&](int clause) {
        if (!nonempty_list(out, clause) ||
            out.branch(clause).children.size() < 2) {
            return false;
        }
        auto const &parts = out.branch(clause).children;
        int const lambda_list = parts[1];
        bool const listed =
            (nil && symbol_at(out, lambda_list) == *nil) ||
            (!out.is_leaf(lambda_list) &&
             out.branch(lambda_list).tag == reader::datum_branch::list);
        bool const tested = std::ranges::any_of(parts, [&](int part) {
            auto const *keyword =
                out.is_leaf(part)
                    ? std::get_if<reader::datum_keyword>(&out.leaf(part))
                    : nullptr;
            return keyword != nullptr && test && keyword->id == *test;
        });
        return symbol_at(out, parts[0]).valid() && listed && !tested;
    });
    if (!well_formed) {
        return foundation::parse_error{
            {}, "restart-case clauses are (name lambda-list form...)"};
    }
    auto const block = fresh("RESTART-CASE");
    auto const arguments = fresh("ARGUMENTS");
    if (!block.has_value()) {
        return block.error();
    }
    if (!arguments.has_value()) {
        return arguments.error();
    }
    struct arms {
        children items;
        children statements;
    };
    auto const built = foundation::fold_left_short(
        clauses, arms{},
        [&](arms made, int clause) -> foundation::result<arms> {
            if (made.items.size() + 3 >= made.items.capacity() ||
                made.statements.size() + 4 >= made.statements.capacity()) {
                return foundation::parse_error{{},
                                               "macro expansion list too wide"};
            }
            auto const tag = fresh("CLAUSE");
            if (!tag.has_value()) {
                return tag.error();
            }
            int const name = out.branch(clause).children[0];
            return foundation::and_then(
                form("QUOTE", pack({name})), [&](int quoted) {
                    return foundation::and_then(
                        restart_lambda(arguments.value(), tag.value()),
                        [&](int restart) {
                            return foundation::and_then(
                                symbol_node(tag.value()), [&](int label) {
                                    return foundation::fmap(
                                        [&](int exit) {
                                            made.items.push_back(quoted);
                                            made.items.push_back(restart);
                                            made.statements.push_back(label);
                                            made.statements.push_back(exit);
                                            return made;
                                        },
                                        restart_exit(block.value(),
                                                     arguments.value(),
                                                     clause));
                                });
                        });
                });
        });
    return foundation::and_then(built, [&](arms const &made) {
        auto const established = foundation::and_then(
            bind_cluster("%RESTART-BIND", made.items, pack({protected_form})),
            [&](int bound) {
                return foundation::and_then(
                    symbol_node(block.value()), [&](int name) {
                        return form("RETURN-FROM", pack({name, bound}));
                    });
            });
        auto const binding = foundation::and_then(
            symbol_node(arguments.value()), [&](int variable) {
                return foundation::and_then(named("NIL"), [&](int none) {
                    return foundation::and_then(
                        branch(reader::datum_branch::list,
                               pack({variable, none})),
                        [&](int pair) {
                            return branch(reader::datum_branch::list,
                                          pack({pair}));
                        });
                });
            });
        return foundation::and_then(established, [&](int first) {
            auto statements = pack({first});
            statements.append_range(made.statements);
            return foundation::and_then(
                form("TAGBODY", std::move(statements)), [&](int body) {
                    return foundation::and_then(binding, [&](int bindings) {
                        return foundation::and_then(
                            form("LET", pack({bindings, body})),
                            [&](int scope) {
                                return foundation::and_then(
                                    symbol_node(block.value()), [&](int name) {
                                        return form("BLOCK",
                                                    pack({name, scope}));
                                    });
                            });
                    });
                });
        });
    });
}

/// `(with-simple-restart (name format-control argument...) form...)`
/// becomes `(restart-case (progn form...) (name () (values nil t)))`.
/// The format control and its arguments only report the restart, and no
/// report is printed, so they are never evaluated; SBCL too evaluates them
/// only when a report is asked for.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::with_simple_restart(
    children const &values) -> foundation::result<int> {
    if (values.size() < 2 || !nonempty_list(out, values[1]) ||
        out.branch(values[1]).children.size() < 2 ||
        !symbol_at(out, out.branch(values[1]).children[0]).valid()) {
        return foundation::parse_error{
            {}, "with-simple-restart takes (name format-control argument...)"};
    }
    int const name = out.branch(values[1]).children[0];
    auto const result = foundation::and_then(named("NIL"), [&](int none) {
        return foundation::and_then(named("T"), [&](int truth) {
            return form("VALUES", pack({none, truth}));
        });
    });
    auto const clause = foundation::and_then(result, [&](int returned) {
        return foundation::and_then(named("NIL"), [&](int lambda_list) {
            return branch(reader::datum_branch::list,
                          pack({name, lambda_list, returned}));
        });
    });
    children body;
    body.append_range(values | std::views::drop(2));
    return foundation::and_then(clause, [&](int restart) {
        return foundation::and_then(
            form("PROGN", std::move(body)), [&](int sequence) {
                return restart_case(sequence, pack({restart}));
            });
    });
}
// d6224306-79ce-4336-9790-cff4d33be2b5 end

// c209d45d-c0db-4323-a33c-7841ea728d4f
/// `(with-output-to-string (var) form...)` becomes
/// `(let ((var (make-string-output-stream)))
///    (unwind-protect (progn form... (get-output-stream-string var))
///      (close var)))`,
/// so the stream is closed however the forms exit, as CLHS says, and the
/// text is taken before it is.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::output_string(
    children const &values) -> foundation::result<int> {
    if (values.size() < 2 || !nonempty_list(out, values[1]) ||
        !symbol_at(out, out.branch(values[1]).children[0]).valid()) {
        return foundation::parse_error{
            {}, "with-output-to-string takes (variable) and forms"};
    }
    if (out.branch(values[1]).children.size() > 1) {
        return foundation::parse_error{
            {},
            "with-output-to-string: a string argument or element type is "
            "not implemented"};
    }
    symbol::symbol_id const variable =
        symbol_at(out, out.branch(values[1]).children[0]);
    // Each use of the variable is its own node.
    auto const used = [&](std::string_view name) {
        return foundation::and_then(symbol_node(variable), [&](int stream) {
            return form(name, pack({stream}));
        });
    };
    auto const binding = foundation::and_then(
        form("MAKE-STRING-OUTPUT-STREAM", pack({})), [&](int made) {
            return foundation::and_then(symbol_node(variable), [&](int name) {
                return foundation::and_then(
                    branch(reader::datum_branch::list, pack({name, made})),
                    [&](int bound) {
                        return branch(reader::datum_branch::list,
                                      pack({bound}));
                    });
            });
        });
    auto const protected_form =
        foundation::and_then(used("GET-OUTPUT-STREAM-STRING"), [&](int taken) {
            children body;
            body.append_range(values | std::views::drop(2));
            body.push_back(taken);
            return foundation::and_then(
                form("PROGN", std::move(body)), [&](int sequence) {
                    return foundation::and_then(used("CLOSE"), [&](int closed) {
                        return form("UNWIND-PROTECT", pack({sequence, closed}));
                    });
                });
        });
    return foundation::and_then(binding, [&](int bindings) {
        return foundation::and_then(protected_form, [&](int body) {
            return form("LET", pack({bindings, body}));
        });
    });
}
// c209d45d-c0db-4323-a33c-7841ea728d4f end

// e266b68f-7c4b-4e19-b0db-0c0c55165237
/// The loop DO, DO*, DOTIMES and DOLIST share:
/// `(block nil
///    (let (binding...) declaration...
///      (tagbody top (if test (go end)) statement... step (go top) end)
///      result...))`,
/// with LET* for a sequential iteration, and the result forms in a PROGN.
/// A variable with no initial form starts as `nil`. The tags are
/// uninterned, so no tag in the body can name them, and the body's own
/// atoms are its tags, as in any TAGBODY.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::iteration(
    bool sequential, loop_variables const &variables, int test,
    children const &results, children const &body) -> foundation::result<int> {
    if (body.size() + 5 > body.capacity()) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    }
    auto const declare = symbols.find("DECLARE");
    auto const split = std::ranges::find_if_not(body, [&](int form) {
        return declare && head_id(out, form) == *declare;
    });
    auto const bindings = foundation::fold_left_short(
        variables, children{},
        [&](children done,
            loop_variable const &variable) -> foundation::result<children> {
            auto const init = variable.init >= 0
                                  ? foundation::result<int>{variable.init}
                                  : named("NIL");
            return foundation::and_then(init, [&](int value) {
                return foundation::fmap(
                    [&](int bound) {
                        done.push_back(bound);
                        return done;
                    },
                    binding(variable.name, value));
            });
        });
    auto const ending = results.empty() ? named("NIL")
                        : results.size() == 1
                            ? foundation::result<int>{results[0]}
                            : form("PROGN", results);
    auto const loop = foundation::and_then(fresh("TOP"), [&](symbol::symbol_id
                                                                 top) {
        return foundation::and_then(fresh("END"), [&](symbol::symbol_id end) {
            auto const exit = foundation::and_then(jump(end), [&](int leave) {
                return form("IF", pack({test, leave}));
            });
            return foundation::and_then(exit, [&](int first) {
                return foundation::and_then(
                    steps(sequential, variables), [&](children const &stepped) {
                        return foundation::and_then(jump(top), [&](int again) {
                            return foundation::and_then(
                                symbol_node(top), [&](int start) {
                                    return foundation::and_then(
                                        symbol_node(end), [&](int finish) {
                                            children statements =
                                                pack({start, first});
                                            statements.append_range(
                                                std::ranges::subrange(
                                                    split, body.end()));
                                            statements.append_range(stepped);
                                            statements.push_back(again);
                                            statements.push_back(finish);
                                            return form("TAGBODY",
                                                        std::move(statements));
                                        });
                                });
                        });
                    });
            });
        });
    });
    auto const scope =
        foundation::and_then(bindings, [&](children const &bound) {
            return foundation::and_then(
                branch(reader::datum_branch::list, bound), [&](int list) {
                    return foundation::and_then(loop, [&](int tagged) {
                        return foundation::and_then(ending, [&](int answer) {
                            children forms = pack({list});
                            forms.append_range(
                                std::ranges::subrange(body.begin(), split));
                            forms.push_back(tagged);
                            forms.push_back(answer);
                            return form(sequential ? "LET*" : "LET",
                                        std::move(forms));
                        });
                    });
                });
        });
    return foundation::and_then(scope, [&](int bound) {
        return foundation::and_then(named("NIL"), [&](int nil) {
            return form("BLOCK", pack({nil, bound}));
        });
    });
}

/// `(go tag)`.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::jump(
    symbol::symbol_id tag) -> foundation::result<int> {
    return foundation::and_then(
        symbol_node(tag), [&](int name) { return form("GO", pack({name})); });
}

/// The forms that step @p variables: a SETQ of each variable with a step
/// form, in order, for a sequential iteration; for a parallel one with
/// more than one, a LET that evaluates every step form first, then SETQs
/// of the variables from it.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::steps(
    bool sequential, loop_variables const &variables)
    -> foundation::result<children> {
    loop_variables stepped;
    stepped.append_range(
        variables |
        std::views::filter([](loop_variable const &v) { return v.step >= 0; }));
    auto const assign = [&](children done, symbol::symbol_id name,
                            int value) -> foundation::result<children> {
        return foundation::and_then(symbol_node(name), [&](int variable) {
            return foundation::fmap(
                [&](int set) {
                    done.push_back(set);
                    return done;
                },
                form("SETQ", pack({variable, value})));
        });
    };
    if (sequential || stepped.size() < 2) {
        return foundation::fold_left_short(
            stepped, children{},
            [&](children done, loop_variable const &variable) {
                return assign(std::move(done), variable.name, variable.step);
            });
    }
    struct held {
        children bindings{};
        names_list names{};
    };
    auto const temporaries = foundation::fold_left_short(
        stepped, held{},
        [&](held done,
            loop_variable const &variable) -> foundation::result<held> {
            return foundation::and_then(
                fresh("STEP"), [&](symbol::symbol_id temporary) {
                    return foundation::fmap(
                        [&](int bound) {
                            done.bindings.push_back(bound);
                            done.names.push_back(temporary);
                            return done;
                        },
                        binding(temporary, variable.step));
                });
        });
    return foundation::and_then(temporaries, [&](held const &made) {
        auto const assignments = foundation::fold_left_short(
            std::views::zip(stepped, made.names), children{},
            [&](children done, auto const &pair) {
                auto const &[variable, temporary] = pair;
                return foundation::and_then(
                    symbol_node(temporary), [&](int value) {
                        return assign(std::move(done), variable.name, value);
                    });
            });
        return foundation::and_then(assignments, [&](children const &sets) {
            return foundation::and_then(
                branch(reader::datum_branch::list, made.bindings),
                [&](int list) {
                    children forms = pack({list});
                    forms.append_range(sets);
                    return foundation::fmap([](int let) { return pack({let}); },
                                            form("LET", std::move(forms)));
                });
        });
    });
}

/// `(dotimes (variable count [result]) form...)` evaluates count once,
/// then runs the forms with the variable bound to 0, 1, and so on below
/// it. The variable is bound once and stepped, as SBCL does, so a closure
/// over it sees its last value; after the last pass it is the number of
/// passes, which the result form sees (CLHS DOTIMES).
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::times(
    children const &values) -> foundation::result<int> {
    if (values.size() < 2 || !nonempty_list(out, values[1]) ||
        out.branch(values[1]).children.size() < 2 ||
        out.branch(values[1]).children.size() > 3 ||
        !symbol_at(out, out.branch(values[1]).children[0]).valid()) {
        return foundation::parse_error{
            {}, "dotimes takes (variable count [result]) and forms"};
    }
    auto const &spec = out.branch(values[1]).children;
    symbol::symbol_id const variable = symbol_at(out, spec[0]);
    children body;
    body.append_range(values | std::views::drop(2));
    children results;
    results.append_range(spec | std::views::drop(2));
    auto const use = [&] { return symbol_node(variable); };
    return foundation::and_then(fresh("COUNT"), [&](symbol::symbol_id count) {
        auto const zero = leaf(reader::datum_atom{reader::datum_fixnum{0}});
        auto const step = foundation::and_then(
            use(), [&](int name) { return form("1+", pack({name})); });
        auto const test = foundation::and_then(use(), [&](int name) {
            return foundation::and_then(symbol_node(count), [&](int limit) {
                return form(">=", pack({name, limit}));
            });
        });
        return foundation::and_then(zero, [&](int start) {
            return foundation::and_then(step, [&](int next) {
                return foundation::and_then(test, [&](int done) {
                    loop_variables variables;
                    variables.push_back({count, spec[1], -1});
                    variables.push_back({variable, start, next});
                    return iteration(false, variables, done, results, body);
                });
            });
        });
    });
}

/// `(dolist (variable list [result]) form...)` evaluates list once, then
/// runs the forms with the variable bound to each element in turn, and
/// to `nil` when the result form is evaluated (CLHS DOLIST):
/// `(block nil
///    (let ((#:tail list))
///      (tagbody top (if (null #:tail) (go end))
///        (let ((variable (car #:tail))) declaration... (tagbody form...))
///        (setq #:tail (cdr #:tail)) (go top) end)
///      (let ((variable nil)) result)))`.
/// Each pass binds the variable afresh, as SBCL does, so a closure made
/// in one pass keeps that pass's element. CLHS leaves this open.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::each(
    children const &values) -> foundation::result<int> {
    if (values.size() < 2 || !nonempty_list(out, values[1]) ||
        out.branch(values[1]).children.size() < 2 ||
        out.branch(values[1]).children.size() > 3 ||
        !symbol_at(out, out.branch(values[1]).children[0]).valid()) {
        return foundation::parse_error{
            {}, "dolist takes (variable list [result]) and forms"};
    }
    auto const &spec = out.branch(values[1]).children;
    symbol::symbol_id const variable = symbol_at(out, spec[0]);
    auto const body = values | std::views::drop(2);
    auto const declare = symbols.find("DECLARE");
    auto const split = std::ranges::find_if_not(body, [&](int form) {
        return declare && head_id(out, form) == *declare;
    });
    auto const bound = [&](int value, children forms) {
        return foundation::and_then(binding(variable, value), [&](int one) {
            return foundation::and_then(
                branch(reader::datum_branch::list, pack({one})), [&](int list) {
                    children all = pack({list});
                    all.append_range(forms);
                    return form("LET", std::move(all));
                });
        });
    };
    return foundation::and_then(fresh("TAIL"), [&](symbol::symbol_id tail) {
        auto const of = [&](std::string_view name) {
            return foundation::and_then(symbol_node(tail), [&](int list) {
                return form(name, pack({list}));
            });
        };
        auto const pass = foundation::and_then(of("CAR"), [&](int first) {
            children statements;
            statements.append_range(std::ranges::subrange(split, body.end()));
            return foundation::and_then(
                form("TAGBODY", std::move(statements)), [&](int tagged) {
                    children forms;
                    forms.append_range(
                        std::ranges::subrange(body.begin(), split));
                    forms.push_back(tagged);
                    return bound(first, std::move(forms));
                });
        });
        auto const advance = foundation::and_then(of("CDR"), [&](int rest) {
            return foundation::and_then(symbol_node(tail), [&](int name) {
                return form("SETQ", pack({name, rest}));
            });
        });
        auto const ending =
            spec.size() < 3
                ? named("NIL")
                : foundation::and_then(
                      named("NIL"),
                      [&](int nil) { return bound(nil, pack({spec[2]})); });
        auto const loop =
            foundation::and_then(fresh("TOP"), [&](symbol::symbol_id top) {
                return foundation::and_then(fresh("END"), [&](symbol::symbol_id
                                                                  end) {
                    auto const exit =
                        foundation::and_then(of("NULL"), [&](int test) {
                            return foundation::and_then(
                                jump(end), [&](int leave) {
                                    return form("IF", pack({test, leave}));
                                });
                        });
                    return foundation::and_then(exit, [&](int first) {
                        return foundation::and_then(pass, [&](int once) {
                            return foundation::and_then(advance, [&](int next) {
                                return foundation::and_then(
                                    jump(top), [&](int again) {
                                        return foundation::and_then(
                                            symbol_node(top), [&](int start) {
                                                return foundation::and_then(
                                                    symbol_node(end),
                                                    [&](int finish) {
                                                        return form(
                                                            "TAGBODY",
                                                            pack({start, first,
                                                                  once, next,
                                                                  again,
                                                                  finish}));
                                                    });
                                            });
                                    });
                            });
                        });
                    });
                });
            });
        auto const scope =
            foundation::and_then(binding(tail, spec[1]), [&](int held) {
                return foundation::and_then(
                    branch(reader::datum_branch::list, pack({held})),
                    [&](int list) {
                        return foundation::and_then(loop, [&](int tagged) {
                            return foundation::and_then(
                                ending, [&](int answer) {
                                    return form("LET",
                                                pack({list, tagged, answer}));
                                });
                        });
                    });
            });
        return foundation::and_then(scope, [&](int inner) {
            return foundation::and_then(named("NIL"), [&](int nil) {
                return form("BLOCK", pack({nil, inner}));
            });
        });
    });
}

/// `(do ((variable [init [step]])...) (test result...) form...)`, and DO*,
/// whose variables are bound and stepped in sequence rather than in
/// parallel (CLHS DO).
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::iterate(
    bool sequential, children const &values) -> foundation::result<int> {
    foundation::parse_error const malformed{
        {},
        sequential ? "do* takes variable specifications, an end clause "
                     "and forms"
                   : "do takes variable specifications, an end clause "
                     "and forms"};
    if (values.size() < 3 || !nonempty_list(out, values[2])) {
        return malformed;
    }
    auto const nil = symbols.find("NIL");
    bool const none =
        out.is_leaf(values[1]) && nil && symbol_at(out, values[1]) == *nil;
    if (!none && (out.is_leaf(values[1]) ||
                  out.branch(values[1]).tag != reader::datum_branch::list)) {
        return malformed;
    }
    children specs;
    if (!none) {
        specs.append_range(out.branch(values[1]).children);
    }
    auto const variables = foundation::fold_left_short(
        specs, loop_variables{},
        [&](loop_variables done,
            int spec) -> foundation::result<loop_variables> {
            if (symbol_at(out, spec).valid()) {
                done.push_back({symbol_at(out, spec), -1, -1});
                return done;
            }
            if (!nonempty_list(out, spec) ||
                out.branch(spec).children.size() > 3 ||
                !symbol_at(out, out.branch(spec).children[0]).valid()) {
                return malformed;
            }
            auto const &parts = out.branch(spec).children;
            done.push_back({symbol_at(out, parts[0]),
                            parts.size() > 1 ? parts[1] : -1,
                            parts.size() > 2 ? parts[2] : -1});
            return done;
        });
    auto const &clause = out.branch(values[2]).children;
    children results;
    results.append_range(clause | std::views::drop(1));
    children body;
    body.append_range(values | std::views::drop(3));
    return foundation::and_then(variables, [&](loop_variables const &bound) {
        return iteration(sequential, bound, clause[0], results, body);
    });
}

/// `(loop form...)`, the simple LOOP, runs the forms again and again until
/// something transfers control out; RETURN leaves its implicit NIL block.
/// An atom among the forms makes it the extended LOOP, which is diagnosed.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::forever(
    children const &values) -> foundation::result<int> {
    if (std::ranges::any_of(values | std::views::drop(1),
                            [&](int form) { return out.is_leaf(form); })) {
        return foundation::parse_error{
            {}, "loop: the extended LOOP is not implemented"};
    }
    if (values.size() + 2 > values.capacity()) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    }
    auto const body =
        foundation::and_then(fresh("TOP"), [&](symbol::symbol_id top) {
            return foundation::and_then(symbol_node(top), [&](int start) {
                return foundation::and_then(jump(top), [&](int again) {
                    children statements = pack({start});
                    statements.append_range(values | std::views::drop(1));
                    statements.push_back(again);
                    return form("TAGBODY", std::move(statements));
                });
            });
        });
    return foundation::and_then(body, [&](int tagged) {
        return foundation::and_then(named("NIL"), [&](int nil) {
            return form("BLOCK", pack({nil, tagged}));
        });
    });
}
// e266b68f-7c4b-4e19-b0db-0c0c55165237 end

// 7c8067c3-ba7d-452e-97b7-ce4b7eea7d8a
/// `(setf place object...)` stores each object in its place in turn, and
/// returns the last object, or `nil` with none (CLHS SETF).
///
/// One pair becomes one storing form, and several become a PROGN of them,
/// so each pair's place and object are evaluated before the next pair's.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::setf(
    children const &values) -> foundation::result<int> {
    auto const pairs = values | std::views::drop(1);
    if (pairs.size() % 2 != 0) {
        return foundation::parse_error{
            {}, "setf takes places and objects in pairs"};
    }
    if (pairs.empty()) {
        return named("NIL");
    }
    auto const stores = foundation::fold_left_short(
        pairs | std::views::chunk(2), children{},
        [&](children made, auto const &pair) -> foundation::result<children> {
            return foundation::fmap(
                [&](int stored) {
                    made.push_back(stored);
                    return made;
                },
                store(pair[0], pair[1]));
        });
    return foundation::and_then(stores, [&](children const &forms) {
        return forms.size() == 1 ? foundation::result<int>{forms[0]}
                                 : form("PROGN", forms);
    });
}

/// The form that stores @p object in @p place, and returns it.
///
/// A variable is stored by SETQ. A place on a list stores through RPLACA
/// or RPLACD, and reads the object back with CAR or CDR, since RPLACA
/// returns the cons: `(setf (nth n list) v)` becomes
/// `(car (rplaca (nthcdr n list) v))`. ELT, SVREF, AREF, CHAR and SCHAR
/// call a store builtin that takes the place's arguments and the object
/// and returns the object. Every form calls functions only, so each of the
/// place's arguments, and then the object, is evaluated once, left to
/// right, as CLHS 5.1.1.1 requires, and no temporary variable is bound.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::store(
    int place, int object) -> foundation::result<int> {
    return foundation::and_then(
        shape_of(place), [&](std::optional<place_form> const &shape) {
            children operands;
            if (!shape) {
                operands.push_back(place);
            } else {
                operands.append_range(out.branch(place).children |
                                      std::views::drop(1));
            }
            return store_form(shape, std::move(operands), object);
        });
}

/// The shape of @p place: empty for a variable, or the entry of
/// @ref place_forms its operator names, after checking how many arguments
/// it has.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::shape_of(int place)
    -> foundation::result<std::optional<place_form>> {
    if (out.is_leaf(place)) {
        if (!symbol_at(out, place).valid()) {
            return foundation::parse_error{
                {}, "setf place must be a variable or a form"};
        }
        return std::optional<place_form>{};
    }
    auto const id = head_id(out, place);
    auto const names = [&](place_form const &candidate) {
        auto const found = symbols.find(candidate.name);
        return id.valid() && found && *found == id;
    };
    auto const found = std::ranges::find_if(place_forms, names);
    if (found == place_forms.end()) {
        return foundation::parse_error{{}, "setf place is not supported"};
    }
    if (static_cast<int>(out.branch(place).children.size()) - 1 !=
        found->arguments) {
        return foundation::parse_error{
            {}, "setf place has the wrong number of arguments"};
    }
    return std::optional<place_form>{*found};
}

/// The form that stores @p object in a place of shape @p shape whose
/// arguments, or whose variable, are @p operands.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::store_form(
    std::optional<place_form> const &shape, children operands, int object)
    -> foundation::result<int> {
    if (!shape) {
        return form("SETQ", pack({operands[0], object}));
    }
    if (shape->how == place_kind::builtin) {
        operands.push_back(object);
        return form(shape->store, std::move(operands));
    }
    auto const cell = [&]() -> foundation::result<int> {
        if (shape->how == place_kind::nth) {
            return form("NTHCDR", pack({operands[0], operands[1]}));
        }
        if (shape->ordinal == 0) {
            return operands[0];
        }
        return foundation::and_then(
            leaf(reader::datum_atom{reader::datum_fixnum{shape->ordinal}}),
            [&](int index) {
                return form("NTHCDR", pack({index, operands[0]}));
            });
    };
    bool const tail = shape->how == place_kind::rest;
    return foundation::and_then(cell(), [&](int at) {
        return foundation::and_then(
            form(tail ? "RPLACD" : "RPLACA", pack({at, object})),
            [&](int replaced) {
                return form(tail ? "CDR" : "CAR", pack({replaced}));
            });
    });
}
// 7c8067c3-ba7d-452e-97b7-ce4b7eea7d8a end

// a9c4f5f4-a7e3-4eb7-ab19-7cd81a1b16c3
/// Binds each argument of @p place to a fresh temporary.
///
/// A macro that reads a place and then stores into it uses the place's
/// arguments twice, so it evaluates each once into an uninterned variable,
/// left to right (CLHS 5.1.1.1), and both forms refer to the variables. A
/// variable place needs none: reading and storing it evaluates nothing.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::access(int place)
    -> foundation::result<place_access> {
    return foundation::and_then(
        shape_of(place),
        [&](std::optional<place_form> const &shape)
            -> foundation::result<place_access> {
            if (!shape) {
                place_access variable{};
                variable.names.push_back(symbol_at(out, place));
                return variable;
            }
            children arguments;
            arguments.append_range(out.branch(place).children |
                                   std::views::drop(1));
            return foundation::fold_left_short(
                arguments, place_access{shape},
                [&](place_access made,
                    int argument) -> foundation::result<place_access> {
                    return foundation::and_then(
                        fresh("PLACE"), [&](symbol::symbol_id name) {
                            return foundation::fmap(
                                [&](int bound) {
                                    made.names.push_back(name);
                                    made.bindings.push_back(bound);
                                    return made;
                                },
                                binding(name, argument));
                        });
                });
        });
}

/// A new leaf for each of @p place's names, for one reading or storing form.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::uses(
    place_access const &place) -> foundation::result<children> {
    return foundation::fold_left_short(
        place.names, children{},
        [&](children made,
            symbol::symbol_id name) -> foundation::result<children> {
            return foundation::fmap(
                [&](int use) {
                    made.push_back(use);
                    return made;
                },
                symbol_node(name));
        });
}

/// The form that reads @p place: the variable, or a call of the place's
/// operator on its temporaries.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::reading(
    place_access const &place) -> foundation::result<int> {
    return foundation::and_then(
        uses(place), [&](children operands) -> foundation::result<int> {
            if (!place.shape) {
                return operands[0];
            }
            return form(place.shape->name, std::move(operands));
        });
}

/// The form that stores @p object in @p place and returns it: SETF's
/// storing form, over the temporaries.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::storing(
    place_access const &place, int object) -> foundation::result<int> {
    return foundation::and_then(uses(place), [&](children operands) {
        return store_form(place.shape, std::move(operands), object);
    });
}

/// `(name value)`, one binding of LET*.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::binding(
    symbol::symbol_id name, int value) -> foundation::result<int> {
    return foundation::and_then(symbol_node(name), [&](int variable) {
        return branch(reader::datum_branch::list, pack({variable, value}));
    });
}

/// `(let* bindings . body)`, or the body alone with no bindings.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::sequential(
    children const &bindings, children const &body) -> foundation::result<int> {
    if (bindings.empty()) {
        return body.size() == 1 ? foundation::result<int>{body[0]}
                                : form("PROGN", body);
    }
    if (body.size() + 1 >= body.capacity()) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    }
    return foundation::and_then(branch(reader::datum_branch::list, bindings),
                                [&](int list) {
                                    auto all = pack({list});
                                    all.append_range(body);
                                    return form("LET*", std::move(all));
                                });
}

/// One LET* for each of @p groups, outermost first, around @p body.
///
/// Each place's temporaries get their own LET*, so no binding list is wider
/// than one place's, and a later group's forms see the earlier ones.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::nested(
    foundation::static_vector<children, children{}.capacity()> const &groups,
    children const &body) -> foundation::result<int> {
    auto const wrapped = foundation::fold_left_short(
        groups | std::views::reverse, body,
        [&](children inner,
            children const &group) -> foundation::result<children> {
            return foundation::fmap([](int node) { return pack({node}); },
                                    sequential(group, inner));
        });
    return foundation::and_then(
        wrapped, [&](children const &forms) { return sequential({}, forms); });
}

/// `(incf place [delta])` and `(decf place [delta])` store the place's
/// value plus or minus @p delta, 1 by default, and return it.
///
/// `(incf (svref v i) d)` becomes
/// `(let* ((#:place v) (#:place i)) (%set-svref #:place #:place
/// (+ (svref #:place #:place) d)))`: the place's arguments, then its
/// value, then the delta are evaluated once each, in that order.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::modify(
    host_macro op, children const &values) -> foundation::result<int> {
    bool const up = op == host_macro::increment;
    if (values.size() < 2 || values.size() > 3) {
        return foundation::parse_error{
            {},
            up ? "incf takes a place and an optional delta"
               : "decf takes a place and an optional delta"};
    }
    return foundation::and_then(
        access(values[1]), [&](place_access const &place) {
            auto const delta =
                values.size() == 3
                    ? foundation::result<int>{values[2]}
                    : leaf(reader::datum_atom{reader::datum_fixnum{1}});
            return foundation::and_then(delta, [&](int by) {
                return foundation::and_then(reading(place), [&](int old) {
                    return foundation::and_then(
                        form(up ? "+" : "-", pack({old, by})), [&](int sum) {
                            return foundation::and_then(
                                storing(place, sum), [&](int stored) {
                                    return sequential(place.bindings,
                                                      pack({stored}));
                                });
                        });
                });
            });
        });
}

/// `(push item place)` stores `(cons item place)` in the place and returns
/// it, and `(pushnew item place &key ...)` stores
/// `(adjoin item place &key ...)`. The item is evaluated first, so it gets
/// its own temporary when the place has arguments. PUSHNEW's keyword
/// arguments stay in the call to ADJOIN, after the place is read, so they
/// are evaluated after the place's arguments, as CLHS 5.1.1.1 requires,
/// and need no temporaries.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::push(
    host_macro op, children const &values) -> foundation::result<int> {
    bool const adjoins = op == host_macro::push_new;
    if (!adjoins && values.size() != 3) {
        return foundation::parse_error{{}, "push takes an item and a place"};
    }
    if (adjoins && (values.size() < 3 || values.size() % 2 == 0)) {
        return foundation::parse_error{
            {}, "pushnew takes an item, a place and keyword arguments"};
    }
    return foundation::and_then(
        access(values[2]), [&](place_access const &place) {
            auto const item = [&]() -> foundation::result<children> {
                if (place.bindings.empty()) {
                    return pack({values[1]});
                }
                return foundation::and_then(
                    fresh("ITEM"), [&](symbol::symbol_id name) {
                        return foundation::and_then(
                            binding(name, values[1]), [&](int bound) {
                                return foundation::fmap(
                                    [&](int use) { return pack({bound, use}); },
                                    symbol_node(name));
                            });
                    });
            };
            return foundation::and_then(item(), [&](children const &made) {
                children bindings;
                bindings.append_range(made | std::views::take(made.size() - 1));
                bindings.append_range(place.bindings);
                return foundation::and_then(reading(place), [&](int old) {
                    children operands;
                    operands.push_back(made[made.size() - 1]);
                    operands.push_back(old);
                    operands.append_range(values | std::views::drop(3));
                    return foundation::and_then(
                        form(adjoins ? "ADJOIN" : "CONS", std::move(operands)),
                        [&](int cell) {
                            return foundation::and_then(
                                storing(place, cell), [&](int stored) {
                                    return sequential(bindings, pack({stored}));
                                });
                        });
                });
            });
        });
}

/// `(pop place)` stores the CDR of the place's list and returns its CAR;
/// from an empty list it returns `nil` and stores `nil`.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::pop(
    children const &values) -> foundation::result<int> {
    if (values.size() != 2) {
        return foundation::parse_error{{}, "pop takes a place"};
    }
    auto const planned = plan({}, values[1], -1, "LIST");
    return foundation::and_then(planned, [&](planned_places const &made) {
        auto const call = [&](std::string_view name) {
            return foundation::and_then(
                symbol_node(made.names[0]),
                [&](int list) { return form(name, pack({list})); });
        };
        return foundation::and_then(call("CDR"), [&](int rest) {
            return foundation::and_then(
                storing(made.places[0], rest), [&](int stored) {
                    return foundation::and_then(call("CAR"), [&](int first) {
                        return sequential(made.groups[0],
                                          pack({stored, first}));
                    });
                });
        });
    });
}

/// Adds @p place to @p made: its access, and a fresh temporary bound after
/// its arguments to @p object, or to the place's value if @p object is
/// negative.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::plan(
    planned_places made, int place, int object, std::string_view temporary)
    -> foundation::result<planned_places> {
    return foundation::and_then(
        access(place), [&](place_access const &accessed) {
            auto const value = object < 0 ? reading(accessed)
                                          : foundation::result<int>{object};
            return foundation::and_then(value, [&](int initial) {
                return foundation::and_then(
                    fresh(temporary), [&](symbol::symbol_id name) {
                        return foundation::fmap(
                            [&](int bound) {
                                children group = accessed.bindings;
                                group.push_back(bound);
                                made.groups.push_back(group);
                                made.places.push_back(accessed);
                                made.names.push_back(name);
                                return made;
                            },
                            binding(name, initial));
                    });
            });
        });
}

/// Stores each of @p sources' variables in the matching place of @p made,
/// in order, as one form.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::stores(
    planned_places const &made, names_list const &sources)
    -> foundation::result<int> {
    auto const forms = foundation::fold_left_short(
        std::views::zip(made.places, sources), children{},
        [&](children done, auto const &pair) -> foundation::result<children> {
            auto const &[place, source] = pair;
            return foundation::and_then(symbol_node(source), [&](int use) {
                return foundation::fmap(
                    [&](int stored) {
                        done.push_back(stored);
                        return done;
                    },
                    storing(place, use));
            });
        });
    return foundation::and_then(
        forms, [&](children const &all) { return sequential({}, all); });
}

/// `(psetf place object...)` evaluates every place's arguments and every
/// object, left to right, then stores each object, and returns `nil`.
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::parallel_set(
    children const &values) -> foundation::result<int> {
    auto const pairs = values | std::views::drop(1);
    if (pairs.size() % 2 != 0) {
        return foundation::parse_error{
            {}, "psetf takes places and objects in pairs"};
    }
    if (pairs.empty()) {
        return named("NIL");
    }
    auto const planned = foundation::fold_left_short(
        pairs | std::views::chunk(2), planned_places{},
        [&](planned_places made, auto const &pair) {
            return plan(std::move(made), pair[0], pair[1], "NEW");
        });
    return foundation::and_then(planned, [&](planned_places const &made) {
        return foundation::and_then(stores(made, made.names), [&](int all) {
            return foundation::and_then(named("NIL"), [&](int nil) {
                return nested(made.groups, pack({all, nil}));
            });
        });
    });
}

/// `(rotatef place...)` stores each place's old value in the place before
/// it, the first's in the last, and returns `nil`. `(shiftf place...
/// object)` stores each in the place before it, and the object in the
/// last, and returns the first's old value.
///
/// Each place's arguments are evaluated and then its value read, place by
/// place, left to right; SHIFTF's object comes after them all.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::exchange(
    host_macro op, children const &values) -> foundation::result<int> {
    bool const shift = op == host_macro::shift;
    if (shift && values.size() < 3) {
        return foundation::parse_error{{},
                                       "shiftf takes places and a new value"};
    }
    if (values.size() == 1) {
        return named("NIL");
    }
    auto const count = static_cast<int>(values.size()) - (shift ? 2 : 1);
    auto const planned = foundation::fold_left_short(
        values | std::views::drop(1) | std::views::take(count),
        planned_places{}, [&](planned_places made, int place) {
            return plan(std::move(made), place, -1, "OLD");
        });
    auto const completed = foundation::and_then(
        planned,
        [&](planned_places made) -> foundation::result<planned_places> {
            if (!shift) {
                return made;
            }
            return foundation::and_then(
                fresh("NEW"), [&](symbol::symbol_id name) {
                    return foundation::fmap(
                        [&](int bound) {
                            made.groups[made.groups.size() - 1].push_back(
                                bound);
                            made.names.push_back(name);
                            return made;
                        },
                        binding(name, values[values.size() - 1]));
                });
        });
    return foundation::and_then(completed, [&](planned_places const &made) {
        names_list sources;
        sources.append_range(made.names | std::views::drop(1));
        if (!shift) {
            sources.push_back(made.names[0]);
        }
        auto const result = shift ? symbol_node(made.names[0]) : named("NIL");
        return foundation::and_then(result, [&](int value) {
            return foundation::and_then(stores(made, sources), [&](int all) {
                return nested(made.groups, pack({all, value}));
            });
        });
    });
}
// a9c4f5f4-a7e3-4eb7-ab19-7cd81a1b16c3 end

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
                               "MULTIPLE-VALUE-PROG1",
                               "HANDLER-BIND",
                               "HANDLER-CASE",
                               "IGNORE-ERRORS",
                               "RESTART-BIND",
                               "RESTART-CASE",
                               "WITH-SIMPLE-RESTART",
                               "SETF",
                               "INCF",
                               "DECF",
                               "PUSH",
                               "POP",
                               "PSETF",
                               "ROTATEF",
                               "SHIFTF",
                               "PUSHNEW",
                               "WITH-OUTPUT-TO-STRING",
                               "DOTIMES",
                               "DOLIST",
                               "DO",
                               "DO*",
                               "LOOP"};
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

// dcaebf5e-7e99-45f2-a233-f96fed3d666b
/// FLET and LABELS become LET: each local function is an uninterned
/// variable holding its closure, a call to it is a FUNCALL of the
/// variable, and `#'name` is the variable.
///
/// `(flet ((f lambda-list form...)...) body...)` becomes
/// `(let ((#:f (lambda lambda-list (block f form...)))...) body...)`, so the
/// closures are made where FLET is and see the enclosing functions.
/// LABELS binds every variable to `nil` first, then assigns each closure,
/// so each sees them all: `(let ((#:f nil)...) (setq #:f (lambda ...))...
/// body...)`. Declarations at the head of a body stay at its head.
///
/// This runs after every macro has been expanded, so a call a macro wrote
/// into the body is a call like any other. Which definition a name means is
/// lexical: the innermost FLET or LABELS that binds it, where an FLET's own
/// definitions are outside its scope and a LABELS's are inside.
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::local_functions(Tree const &source,
                                                             Symbols &symbols)
    -> foundation::result<Tree> {
    using children = typename Tree::child_list;
    auto const flet = symbols.find("FLET");
    auto const labels = symbols.find("LABELS");
    if (!flet && !labels) {
        return source;
    }
    auto const plans = roles(source, symbols);
    auto const binder = [&](int index) {
        if (index < 0 || (plans[index] != role::expression &&
                          plans[index] != role::statement)) {
            return false;
        }
        auto const head = head_id(source, index);
        return head.valid() &&
               ((flet && head == *flet) || (labels && head == *labels));
    };
    auto const nodes = std::views::iota(0, source.size());
    if (std::ranges::none_of(nodes, binder)) {
        return source;
    }
    auto const nil = symbols.find("NIL");
    // The definitions of a binder: the elements of its second form.
    auto const definitions = [&](int index) -> typename Tree::child_list {
        auto const &parts = source.branch(index).children;
        if (parts.size() < 2 || source.is_leaf(parts[1])) {
            return {};
        }
        return source.branch(parts[1]).children;
    };
    auto const malformed = [&](int index) {
        auto const &parts = source.branch(index).children;
        if (parts.size() < 2) {
            return true;
        }
        if (source.is_leaf(parts[1])) {
            return !nil || symbol_at(source, parts[1]) != *nil;
        }
        return source.branch(parts[1]).tag != reader::datum_branch::list ||
               std::ranges::any_of(definitions(index), [&](int definition) {
                   return !nonempty_list(source, definition) ||
                          source.branch(definition).children.size() < 2 ||
                          !symbol_at(source,
                                     source.branch(definition).children[0])
                               .valid();
               });
    };
    if (std::ranges::any_of(nodes, [&](int index) {
            return binder(index) && malformed(index);
        })) {
        return foundation::parse_error{
            {},
            "flet and labels take (name lambda-list form...) "
            "definitions and forms"};
    }
    builder<Tree, Symbols> ctx{{}, symbols, 0};
    // The variable of each definition, at the definition's index.
    auto const variables = foundation::fold_left_short(
        nodes,
        foundation::static_vector<symbol::symbol_id, Tree{}.capacity()>{},
        [&](auto done, int index) -> foundation::result<decltype(done)> {
            bool const defined =
                plans[index] == role::local_function &&
                binder(source.link(source.link(index).parent).parent);
            if (!defined) {
                done.push_back({});
                return done;
            }
            auto const name =
                symbol_at(source, source.branch(index).children[0]);
            return foundation::fmap(
                [&](symbol::symbol_id made) {
                    done.push_back(made);
                    return done;
                },
                ctx.fresh(symbols.name(name)));
        });
    if (!variables.has_value()) {
        return variables.error();
    }
    auto const &local = variables.value();
    // Inherited: the innermost binder whose definitions a node can call.
    auto const scope = foundation::scan_down<int>(
        source, [&](Tree const &within, int index, int const *parent) {
            if (index == within.root() || !parent) {
                return -1;
            }
            auto const link = within.link(index);
            if (!binder(link.parent)) {
                return *parent;
            }
            bool const outside = flet &&
                                 head_id(within, link.parent) == *flet &&
                                 link.ordinal == 1;
            return outside ? *parent : link.parent;
        });
    // The variable @p name means at @p index, or the invalid id.
    auto const resolve = [&](symbol::symbol_id name, int index) {
        struct search {
            int at;
            symbol::symbol_id found{};
        };
        search state{scope[index]};
        static_cast<void>(
            foundation::trampoline(state, source.size() + 1, [&](search &s) {
                if (s.at < 0) {
                    return foundation::step_status::done;
                }
                auto const defined = definitions(s.at);
                auto const hit =
                    std::ranges::find_if(defined, [&](int definition) {
                        return symbol_at(
                                   source,
                                   source.branch(definition).children[0]) ==
                               name;
                    });
                if (hit != defined.end()) {
                    s.found = local[*hit];
                    return foundation::step_status::done;
                }
                s.at = scope[s.at];
                return foundation::step_status::running;
            }));
        return state.found;
    };
    auto const function = symbols.find("FUNCTION");
    auto const declare = symbols.find("DECLARE");
    auto const declares = [&](int form) {
        return declare && head_id(ctx.out, form) == *declare;
    };
    // `(lambda lambda-list declaration... (block name form...))` of the
    // emitted definition @p made.
    auto const closure = [&](int made) -> foundation::result<int> {
        auto const &parts = ctx.out.branch(made).children;
        auto const forms = parts | std::views::drop(2);
        auto const split = std::ranges::find_if_not(forms, declares);
        children block = ctx.pack({parts[0]});
        block.append_range(std::ranges::subrange(split, forms.end()));
        return foundation::and_then(
            ctx.form("BLOCK", std::move(block)), [&](int named) {
                children lambda = ctx.pack({parts[1]});
                lambda.append_range(
                    std::ranges::subrange(forms.begin(), split));
                lambda.push_back(named);
                return ctx.form("LAMBDA", std::move(lambda));
            });
    };
    // The LET that FLET or LABELS at @p index becomes, from its emitted
    // children @p made.
    auto const lower = [&](int index,
                           children const &made) -> foundation::result<int> {
        bool const recursive = labels && head_id(source, index) == *labels;
        auto const defined = definitions(index);
        children emitted;
        if (!ctx.out.is_leaf(made[1])) {
            emitted.append_range(ctx.out.branch(made[1]).children);
        }
        struct parts {
            children bindings{};
            children assignments{};
        };
        auto const built = foundation::fold_left_short(
            std::views::zip(defined, emitted), parts{},
            [&](parts done, auto const &pair) -> foundation::result<parts> {
                auto const &[definition, emitted_definition] = pair;
                symbol::symbol_id const variable = local[definition];
                auto const made_closure = closure(emitted_definition);
                if (!recursive) {
                    return foundation::and_then(
                        made_closure, [&](int made_one) {
                            return foundation::fmap(
                                [&](int bound) {
                                    done.bindings.push_back(bound);
                                    return done;
                                },
                                ctx.binding(variable, made_one));
                        });
                }
                return foundation::and_then(made_closure, [&](int made_one) {
                    return foundation::and_then(
                        ctx.symbol_node(variable), [&](int target) {
                            return foundation::and_then(
                                ctx.form("SETQ", ctx.pack({target, made_one})),
                                [&](int set) {
                                    done.assignments.push_back(set);
                                    return foundation::and_then(
                                        ctx.named("NIL"), [&](int empty) {
                                            return foundation::fmap(
                                                [&](int bound) {
                                                    done.bindings.push_back(
                                                        bound);
                                                    return done;
                                                },
                                                ctx.binding(variable, empty));
                                        });
                                });
                        });
                });
            });
        return foundation::and_then(built, [&](parts const &all) {
            auto const body = made | std::views::drop(2);
            auto const split = std::ranges::find_if_not(body, declares);
            if (body.size() + all.assignments.size() + 1 >
                children{}.capacity()) {
                return foundation::result<int>{foundation::parse_error{
                    {}, "macro expansion list too wide"}};
            }
            return foundation::and_then(
                ctx.branch(reader::datum_branch::list, all.bindings),
                [&](int list) {
                    children forms = ctx.pack({list});
                    forms.append_range(
                        std::ranges::subrange(body.begin(), split));
                    forms.append_range(all.assignments);
                    forms.append_range(
                        std::ranges::subrange(split, body.end()));
                    return ctx.form("LET", std::move(forms));
                });
        });
    };
    // Paramorphism: a call's head, FUNCTION's operand and a binder's
    // definitions are syntax, read from the source node.
    auto const emitted = foundation::para_short<int>(
        source,
        [&](Tree const &within, int index,
            auto const &layer) -> foundation::result<int> {
            if (auto const *leaf = std::get_if<reader::datum_atom>(&layer)) {
                return ctx.leaf(*leaf);
            }
            auto const &branch = std::get<typename Tree::branch_type>(layer);
            if (binder(index)) {
                return lower(index, branch.children);
            }
            bool const executable = plans[index] == role::expression ||
                                    plans[index] == role::statement;
            auto const &written = within.branch(index).children;
            // `#'name` and `(function name)`.
            bool const quoted_function =
                (branch.tag == reader::datum_branch::function &&
                 written.size() == 1) ||
                (function && head_id(within, index) == *function &&
                 written.size() == 2);
            if (executable && quoted_function) {
                auto const name =
                    symbol_at(within, written[written.size() - 1]);
                auto const variable =
                    name.valid() ? resolve(name, index) : symbol::symbol_id{};
                if (variable.valid()) {
                    return ctx.symbol_node(variable);
                }
            }
            auto const head = head_id(within, index);
            auto const variable = executable && head.valid()
                                      ? resolve(head, index)
                                      : symbol::symbol_id{};
            if (variable.valid()) {
                return foundation::and_then(
                    ctx.symbol_node(variable), [&](int callee) {
                        children call = ctx.pack({callee});
                        call.append_range(branch.children |
                                          std::views::drop(1));
                        return ctx.form("FUNCALL", std::move(call));
                    });
            }
            return ctx.branch(branch.tag, branch.children);
        });
    return foundation::fmap(
        [&](int root) {
            ctx.out.set_root(root);
            return source_order(ctx.out);
        },
        emitted);
}
// dcaebf5e-7e99-45f2-a233-f96fed3d666b end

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
    return foundation::and_then(
        detail::expand_hosts<0>(current.form, symbols,
                                {.rewrites = current.remaining}),
        [&](tree const &expanded) {
            return detail::local_functions(expanded, symbols);
        });
}
// 68d06a55-5bb9-40ad-b5ee-f284dc150c2f end

#endif
