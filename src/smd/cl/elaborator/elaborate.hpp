// src/smd/cl/elaborator/elaborate.hpp                            -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_ELABORATOR_ELABORATE_HPP
#define SRC_SMD_CL_ELABORATOR_ELABORATE_HPP

#include <smd/cl/core/ast.hpp>
#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/result_instances.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree.hpp>
#include <smd/cl/foundation/tagged_tree_instances.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/foundation/traversable.hpp>
#include <smd/cl/reader/datum.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <array>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>

/// The elaborator: lowers a @ref smd::cl::reader::datum_tree, which is what
/// the source said, to a @ref smd::cl::core::core_tree, which is what the
/// program means.
///
/// The reader classifies no special operators; this is where a list stops
/// being a list and becomes a conditional, a sequence, a literal, or a call.
///
/// It runs as three passes, each a named scheme over the tree, and none
/// of them is a recursive descent. A @ref smd::cl::foundation::tagged_tree
/// stores its own base functor — columns keyed by node index: the nodes,
/// and the @ref smd::cl::foundation::tree_link giving each node its
/// parent and its position among that parent's children — and each pass
/// reads columns and produces one more, so the pipeline is nodes, then
/// plans, then emitted core indices. Construction is children-before-
/// parent, so index order is a topological order: ascending is bottom-up,
/// descending is top-down, and no scheme needs a stack, a visitor that
/// recurses, or a bound on nesting depth.
///
/// What makes all three folds rather than scatters is that every pass
/// writes only the row it is standing on. Reading another row is ordinary
/// random access and happens throughout — a parent's role, a child's
/// emitted index — but no pass reaches over and writes someone else's
/// entry. The link column is what buys that for the role pass; without a
/// way to find its parent, a node can only be told what it is by a parent
/// writing into it.
///
/// - **Atoms** (ascending, @c traverse over the result applicative, one
///   column in and one out). Row-wise: every datum atom becomes a
///   @ref smd::cl::core::core_leaf, shape preserved. This is where an
///   atom's *denotation* is decided and diagnosed: `NIL` and `T` become
///   constants, a numeric-tower literal becomes an error (decision D19
///   makes it readable but not yet executable). Because @c traverse visits
///   every leaf, an unreachable atom is diagnosed too, and an atom-level
///   error is reported ahead of any structural one.
/// - **Roles** (descending: @c scan_down, the inherited-attribute
///   scheme, total). Each node asks its parent what position it occupies
///   — an expression, quoted data, the head of a form, or unreached —
///   and the scheme hands over the parent's finished plan through the
///   link column. Reachability falls out: only the root starts
///   reachable. Descending order is what makes the parent's plan final
///   before any child reads it, since a parent's index always exceeds
///   its children's.
/// - **Emission** (ascending: @c para_short, the paramorphism over the
///   result effect). Each node's carrier is its emitted core index, and
///   each layer arrives with its child slots already holding the
///   children's — emission is an int-to-int algebra, tree indices in,
///   core indices out. It is a paramorphism and not a plain catamorphism
///   for one reason: a call's head is read as syntax, a name and not a
///   subexpression, so the algebra reaches back to the source child
///   list. And it is the short-circuiting form because the core tree is
///   a shared arena: past the first error, continuing would spend
///   capacity on nodes that are already discarded.
///
/// The atom pass reads a symbol as a variable reference, which is the
/// value-position reading; the role pass is what decides that a given
/// occurrence is a function name or a piece of data instead. That is not a
/// correction — it is the Lisp-2 rule itself. An atom names a symbol; only
/// its position picks a namespace.
namespace smd::cl::elaborator {

/// Default core-tree node capacity for the convenience entry point.
inline constexpr int default_max_nodes = 256;

/// Default per-node subexpression capacity for the convenience entry point.
inline constexpr int default_max_children = 32;

namespace detail {

// -------------------------------------------------------------------
// Pass one: atoms
// -------------------------------------------------------------------

/// The core leaf each datum atom denotes, read in value position.
///
/// A visitor over one node's alternatives, which is the use of
/// @c std::visit the rules permit: it dispatches an atom, it does not drive
/// the recursion.
// 475cde6b-1633-44fe-96c7-02c60f4c9fd7
struct atom_lowering {
    symbol::symbol_id nil_id{}; ///< `NIL`, if the table has interned it.
    symbol::symbol_id t_id{};   ///< `T`, if the table has interned it.

    constexpr auto operator()(reader::datum_fixnum atom) const
        -> foundation::result<core::core_leaf> {
        return core::core_leaf{core::core_fixnum{atom.value}};
    }

    constexpr auto operator()(reader::datum_symbol atom) const
        -> foundation::result<core::core_leaf> {
        if (atom.id == nil_id) {
            return core::core_leaf{core::core_nil{}};
        }
        if (atom.id == t_id) {
            return core::core_leaf{core::core_t{}};
        }
        return core::core_leaf{core::core_variable{atom.id}};
    }

    constexpr auto operator()(reader::datum_keyword atom) const
        -> foundation::result<core::core_leaf> {
        return core::core_leaf{core::core_keyword{atom.id}};
    }

    constexpr auto operator()(reader::datum_character atom) const
        -> foundation::result<core::core_leaf> {
        return core::core_leaf{core::core_character{atom.value}};
    }

    constexpr auto operator()(reader::datum_string const &atom) const
        -> foundation::result<core::core_leaf> {
        if (atom.length > core::max_string_chars) {
            return foundation::parse_error{{}, "string literal too long"};
        }
        core::core_string literal{};
        literal.length = atom.length;
        std::ranges::copy(atom.view(), literal.storage.begin());
        return core::core_leaf{literal};
    }

    constexpr auto operator()(reader::datum_tower const &atom) const
        -> foundation::result<core::core_leaf> {
        // Decision D19: the tower's syntax lands in the reader ahead of its
        // semantics, so a ratio or a float is "not yet", not "not a
        // number". A bignum is executable: its spelling goes to the
        // machine, which reads it.
        if (atom.kind != reader::tower_kind::bignum) {
            return foundation::parse_error{
                {}, "numeric tower literal is not yet executable"};
        }
        auto const spelling = atom.spelling.view();
        if (std::ssize(spelling) > core::max_string_chars) {
            return foundation::parse_error{{}, "integer literal too long"};
        }
        core::core_bignum literal{};
        literal.length = static_cast<short>(spelling.size());
        literal.radix = static_cast<unsigned char>(atom.radix);
        std::ranges::copy(spelling, literal.storage.begin());
        return core::core_leaf{literal};
    }
};
// 475cde6b-1633-44fe-96c7-02c60f4c9fd7 end

/// The datum tree with its atoms lowered: same shape, same branch tags,
/// @ref core::core_leaf leaves.
template <int MaxNodes, int MaxList>
using lowered_tree =
    foundation::tagged_tree<core::core_leaf, reader::datum_branch, MaxNodes,
                            MaxList>;

/// Returns the id @p name is interned under, or the invalid id if the table
/// has never seen it.
///
/// An operator this returns the invalid id for cannot occur in the form:
/// the reader interns every symbol it reads, so a name absent from the
/// table is a name absent from the source. Recognition therefore needs no
/// interning, and comparison is by id (decision D12), never by string.
template <class SymbolTable>
[[nodiscard]] constexpr auto find_or_invalid(SymbolTable const &symbols,
                                             std::string_view name)
    -> symbol::symbol_id {
    auto const found = symbols.find(name);
    return found ? *found : symbol::symbol_id{};
}

/// Interning that diagnoses a full table rather than asserting.
///
/// It lived here until the evaluator wanted a third copy of it; it is now
/// @ref symbol::intern_checked. The calls below would find it by
/// argument-dependent lookup anyway — a table is a @c symbol type — so this
/// declaration is here to say where it went, and it is also why the two
/// definitions could not have coexisted.
using symbol::intern_checked;

/// Lowers every atom of @p form, leftmost bad atom winning.
template <int MaxNodes, int MaxList, class SymbolTable>
[[nodiscard]] constexpr auto
lower_atoms(reader::datum_tree<MaxNodes, MaxList> const &form,
            SymbolTable const &symbols)
    -> foundation::result<lowered_tree<MaxNodes, MaxList>> {
    atom_lowering const denotation{find_or_invalid(symbols, "NIL"),
                                   find_or_invalid(symbols, "T")};
    return foundation::traverse(
        [&denotation](reader::datum_atom const &atom) {
            return std::visit(denotation, atom);
        },
        form);
}

// -------------------------------------------------------------------
// Pass two: roles
// -------------------------------------------------------------------

/// What position a datum node occupies in the form being elaborated.
enum class node_role : unsigned char {
    unreachable,    ///< Not part of the program; emits nothing.
    evaluate,       ///< An expression position.
    quote_datum,    ///< Literal data.
    function_name,  ///< FUNCTION operand: symbol or lambda expression.
    binding_list,   ///< LET binding syntax.
    binding_spec,   ///< One LET binding and its optional initializer.
    lambda_list,    ///< Parameter syntax, with initializer subforms.
    parameter_spec, ///< A parameter name or initialized specification.
    operator_name   ///< The head of a compound form, consumed by its parent.
};

/// Which form a compound datum in @ref node_role::evaluate denotes.
enum class form_kind : unsigned char {
    call,                 ///< An ordinary function call.
    conditional,          ///< `if`.
    sequence,             ///< `progn`.
    quotation,            ///< `quote`.
    definition,           ///< `defun`.
    named_block,          ///< `block`.
    block_exit,           ///< `return-from`.
    protection,           ///< `unwind-protect`.
    lambda,               ///< Anonymous function.
    function,             ///< FUNCTION special operator.
    parallel_bindings,    ///< LET.
    sequential_bindings,  ///< LET*.
    assignment,           ///< SETQ.
    variable_definition,  ///< DEFVAR or DEFPARAMETER.
    dynamic_catch,        ///< CATCH.
    dynamic_throw,        ///< THROW.
    tagged_body,          ///< TAGBODY.
    tag_transfer,         ///< GO.
    value_spreading_call, ///< MULTIPLE-VALUE-CALL.
    declaration           ///< DECLARE, consumed by its enclosing body.
};

// 20b081ea-5806-495c-8476-d89fee98acdc
/// How a form reads the children after its head: how many of them are
/// *names* rather than subforms, and what every later child is.
///
/// The ordinary prefix treats names as syntax, read by the emission pass.
/// Lambda lists get their own role before this prefix is consulted, exposing
/// initializer subforms while keeping binding names out of expression roles.
/// Nothing here bounds nesting or needs a stack: this remains one inherited
/// attribute over the tree's link column.
struct child_roles {
    int names = 0; ///< Children after the head that are names, not subforms.
    node_role rest =
        node_role::evaluate; ///< What every child past the names is.

    // HIDDEN FRIEND
    friend constexpr auto operator==(child_roles, child_roles)
        -> bool = default;
};

/// Returns how @p form reads its children.
[[nodiscard]] constexpr auto roles_of(form_kind form) -> child_roles {
    switch (form) {
    case form_kind::quotation:
        return child_roles{0, node_role::quote_datum};
    case form_kind::lambda:
    case form_kind::parallel_bindings:
    case form_kind::sequential_bindings:
        return child_roles{1, node_role::evaluate};
    case form_kind::function:
        return child_roles{0, node_role::function_name};
    case form_kind::definition:
        return child_roles{2, node_role::evaluate};
    case form_kind::named_block:
    case form_kind::block_exit:
        return child_roles{1, node_role::evaluate};
    case form_kind::tag_transfer:
        return child_roles{0, node_role::unreachable};
    case form_kind::call:
    case form_kind::conditional:
    case form_kind::sequence:
    case form_kind::protection:
    case form_kind::dynamic_catch:
    case form_kind::dynamic_throw:
    case form_kind::tagged_body:
    case form_kind::value_spreading_call:
    case form_kind::assignment:
    case form_kind::variable_definition:
    case form_kind::declaration:
        break;
    }
    return child_roles{0, node_role::evaluate};
}
// 20b081ea-5806-495c-8476-d89fee98acdc end

/// What one pass has decided about one node, for the next pass to use.
struct node_plan {
    node_role role = node_role::unreachable; ///< Its position.
    form_kind form = form_kind::call;        ///< Meaningful when compound.

    // HIDDEN FRIEND
    friend constexpr auto operator==(node_plan, node_plan) -> bool = default;
};

/// The special operators this elaborator recognizes, resolved to ids once
/// per elaboration so that recognition is id comparison (decision D12).
struct operator_ids {
    symbol::symbol_id defvar{};
    symbol::symbol_id defparameter{};
    symbol::symbol_id declare{};
    symbol::symbol_id special{};
    symbol::symbol_id let{};
    symbol::symbol_id let_star{};
    symbol::symbol_id setq{};
    symbol::symbol_id lambda{};               ///< `LAMBDA`.
    symbol::symbol_id function{};             ///< `FUNCTION`.
    symbol::symbol_id quote{};                ///< `QUOTE`.
    symbol::symbol_id conditional{};          ///< `IF`.
    symbol::symbol_id sequence{};             ///< `PROGN`.
    symbol::symbol_id definition{};           ///< `DEFUN`.
    symbol::symbol_id named_block{};          ///< `BLOCK`.
    symbol::symbol_id block_exit{};           ///< `RETURN-FROM`.
    symbol::symbol_id protection{};           ///< `UNWIND-PROTECT`.
    symbol::symbol_id dynamic_catch{};        ///< `CATCH`.
    symbol::symbol_id dynamic_throw{};        ///< `THROW`.
    symbol::symbol_id tagged_body{};          ///< `TAGBODY`.
    symbol::symbol_id tag_transfer{};         ///< `GO`.
    symbol::symbol_id value_spreading_call{}; ///< `MULTIPLE-VALUE-CALL`.
};

/// Resolves the recognized special operators against @p symbols.
template <class SymbolTable>
[[nodiscard]] constexpr auto resolve_operators(SymbolTable const &symbols)
    -> operator_ids {
    return operator_ids{find_or_invalid(symbols, "DEFVAR"),
                        find_or_invalid(symbols, "DEFPARAMETER"),
                        find_or_invalid(symbols, "DECLARE"),
                        find_or_invalid(symbols, "SPECIAL"),
                        find_or_invalid(symbols, "LET"),
                        find_or_invalid(symbols, "LET*"),
                        find_or_invalid(symbols, "SETQ"),
                        find_or_invalid(symbols, "LAMBDA"),
                        find_or_invalid(symbols, "FUNCTION"),
                        find_or_invalid(symbols, "QUOTE"),
                        find_or_invalid(symbols, "IF"),
                        find_or_invalid(symbols, "PROGN"),
                        find_or_invalid(symbols, "DEFUN"),
                        find_or_invalid(symbols, "BLOCK"),
                        find_or_invalid(symbols, "RETURN-FROM"),
                        find_or_invalid(symbols, "UNWIND-PROTECT"),
                        find_or_invalid(symbols, "CATCH"),
                        find_or_invalid(symbols, "THROW"),
                        find_or_invalid(symbols, "TAGBODY"),
                        find_or_invalid(symbols, "GO"),
                        find_or_invalid(symbols, "MULTIPLE-VALUE-CALL")};
}

/// Returns the symbol at the head of @p children, or the invalid id when
/// the head is not a symbol — a nested form, or `NIL` or `T`, both of which
/// the atom pass has already turned into constants.
template <int MaxNodes, int MaxList>
[[nodiscard]] constexpr auto
head_symbol(lowered_tree<MaxNodes, MaxList> const &tree,
            foundation::static_vector<int, MaxList> const &children)
    -> symbol::symbol_id {
    if (children.empty() || !tree.is_leaf(children[0])) {
        return symbol::symbol_id{};
    }
    auto const *named =
        std::get_if<core::core_variable>(&tree.leaf(children[0]));
    return named ? named->id : symbol::symbol_id{};
}

/// Classifies a compound form by the symbol at its head.
[[nodiscard]] constexpr auto classify_head(symbol::symbol_id head,
                                           operator_ids const &operators)
    -> form_kind {
    if (!head.valid()) {
        return form_kind::call;
    }
    if (head == operators.defvar || head == operators.defparameter) {
        return form_kind::variable_definition;
    }
    if (head == operators.declare) {
        return form_kind::declaration;
    }
    if (head == operators.let) {
        return form_kind::parallel_bindings;
    }
    if (head == operators.let_star) {
        return form_kind::sequential_bindings;
    }
    if (head == operators.setq) {
        return form_kind::assignment;
    }
    if (head == operators.lambda) {
        return form_kind::lambda;
    }
    if (head == operators.function) {
        return form_kind::function;
    }
    if (head == operators.quote) {
        return form_kind::quotation;
    }
    if (head == operators.conditional) {
        return form_kind::conditional;
    }
    if (head == operators.sequence) {
        return form_kind::sequence;
    }
    if (head == operators.definition) {
        return form_kind::definition;
    }
    if (head == operators.named_block) {
        return form_kind::named_block;
    }
    if (head == operators.block_exit) {
        return form_kind::block_exit;
    }
    if (head == operators.protection) {
        return form_kind::protection;
    }
    if (head == operators.dynamic_catch) {
        return form_kind::dynamic_catch;
    }
    if (head == operators.dynamic_throw) {
        return form_kind::dynamic_throw;
    }
    if (head == operators.tagged_body) {
        return form_kind::tagged_body;
    }
    if (head == operators.tag_transfer) {
        return form_kind::tag_transfer;
    }
    if (head == operators.value_spreading_call) {
        return form_kind::value_spreading_call;
    }
    return form_kind::call;
}

/// Returns true if the TAGBODY element at @p index is a tag: a symbol or an
/// integer, where `()` is the symbol NIL. Every other element is a statement.
template <int MaxNodes, int MaxList>
[[nodiscard]] constexpr auto
is_go_tag(lowered_tree<MaxNodes, MaxList> const &tree, int index) -> bool {
    if (!tree.is_leaf(index)) {
        auto const &branch = tree.branch(index);
        return branch.tag == reader::datum_branch::list &&
               branch.children.empty();
    }
    auto const &leaf = tree.leaf(index);
    return !std::holds_alternative<core::core_character>(leaf) &&
           !std::holds_alternative<core::core_string>(leaf);
}

/// The role @p index plays, read from its parent instead of written by it.
///
/// The parent's finished plan arrives as @ref
/// smd::cl::foundation::scan_down hands it over — this is the inherited
/// half of an attribute grammar, and the scheme owns the ordering
/// argument: construction is children-before-parent, so the descending
/// scan has settled every parent before any child asks. What remains
/// here is only the question itself.
template <int MaxNodes, int MaxList>
[[nodiscard]] constexpr auto
role_of(lowered_tree<MaxNodes, MaxList> const &tree, int index,
        node_plan const *parent) -> node_role {
    if (index == tree.root()) {
        return node_role::evaluate;
    }
    if (parent == nullptr) {
        // Built but named by no branch, and not the root: unreached.
        return node_role::unreachable;
    }
    auto const link = tree.link(index);
    auto const parent_plan = *parent;
    switch (parent_plan.role) {
    case node_role::unreachable:
    case node_role::operator_name:
        // Nothing below an unreached node; and a compound in head position
        // is diagnosed rather than descended into.
        return node_role::unreachable;
    case node_role::binding_list:
        return node_role::binding_spec;
    case node_role::binding_spec:
        return link.ordinal == 1 ? node_role::evaluate : node_role::unreachable;
    case node_role::lambda_list:
        return tree.is_leaf(index) ? node_role::unreachable
                                   : node_role::parameter_spec;
    case node_role::parameter_spec:
        return link.ordinal == 1 ? node_role::evaluate : node_role::unreachable;
    case node_role::quote_datum:
        return node_role::quote_datum;
    case node_role::function_name:
    case node_role::evaluate:
        break;
    }
    auto const &parent_branch = tree.branch(link.parent);
    if (parent_branch.tag == reader::datum_branch::quote ||
        parent_branch.tag == reader::datum_branch::vector) {
        // A vector literal's elements are data, as a quoted form's are.
        return node_role::quote_datum;
    }
    if (parent_branch.tag == reader::datum_branch::function) {
        return node_role::function_name;
    }
    if (parent_branch.tag != reader::datum_branch::list) {
        // `#(...)` and the backquote family have no evaluated
        // subforms yet: the emission pass reports, and reporting needs no
        // planned child.
        return node_role::unreachable;
    }
    if (link.ordinal == 0) {
        if (parent_plan.form == form_kind::call && !tree.is_leaf(index)) {
            return node_role::evaluate;
        }
        return node_role::operator_name;
    }
    if ((parent_plan.form == form_kind::parallel_bindings ||
         parent_plan.form == form_kind::sequential_bindings) &&
        link.ordinal == 1) {
        return node_role::binding_list;
    }
    if (parent_plan.form == form_kind::declaration) {
        return node_role::unreachable;
    }
    if (parent_plan.form == form_kind::tagged_body && is_go_tag(tree, index)) {
        return node_role::unreachable;
    }
    if (parent_plan.form == form_kind::variable_definition) {
        return link.ordinal == 2 ? node_role::evaluate : node_role::unreachable;
    }
    if (parent_plan.form == form_kind::assignment) {
        return link.ordinal % 2 == 0 ? node_role::evaluate
                                     : node_role::unreachable;
    }
    if ((parent_plan.form == form_kind::lambda && link.ordinal == 1) ||
        (parent_plan.form == form_kind::definition && link.ordinal == 2)) {
        return node_role::lambda_list;
    }
    auto const shape = roles_of(parent_plan.form);
    if (link.ordinal <= shape.names) {
        // A name stays unreachable — the default — so nothing downstream
        // treats it as an expression; the emission pass reads it straight
        // from the source tree.
        return node_role::unreachable;
    }
    return shape.rest;
}

/// Which compound form @p index is, given the @p role it plays.
///
/// Row-wise, unlike @ref role_of: a node's form is decided by the node and
/// its own children's head symbol, never by its parent. Only a node in an
/// expression position has one; everything else keeps the default, which
/// nothing reads.
template <int MaxNodes, int MaxList>
[[nodiscard]] constexpr auto
form_of(lowered_tree<MaxNodes, MaxList> const &tree,
        operator_ids const &operators, int index, node_role role) -> form_kind {
    if ((role != node_role::evaluate && role != node_role::function_name) ||
        tree.is_leaf(index)) {
        return form_kind::call;
    }
    auto const &branch = tree.branch(index);
    if (branch.tag == reader::datum_branch::quote) {
        return form_kind::quotation;
    }
    if (branch.tag != reader::datum_branch::list || branch.children.empty()) {
        // `()` is the constant NIL, and the rest are diagnosed on emission.
        return form_kind::call;
    }
    return classify_head(head_symbol(tree, branch.children), operators);
}

// dc3ee031-e752-4420-a3e8-610face05838
/// Assigns every node its plan: one @ref smd::cl::foundation::scan_down
/// through the link column, the inherited-attribute scheme applied to
/// the attribute it exists for.
///
/// Each step writes one entry — its own — and reads its parent's, so
/// this is a fold over the plan column rather than a scatter into it.
/// The difference is the tree's link column: without it a node cannot
/// find its parent, so the only way to propagate downward is for each
/// parent to write its children's entries.
template <int MaxNodes, int MaxList>
[[nodiscard]] constexpr auto
plan_nodes(lowered_tree<MaxNodes, MaxList> const &tree,
           operator_ids const &operators)
    -> foundation::static_vector<node_plan, MaxNodes> {
    return foundation::scan_down<node_plan>(
        tree, [&operators](lowered_tree<MaxNodes, MaxList> const &within,
                           int index, node_plan const *parent) {
            auto const role = role_of(within, index, parent);
            return node_plan{role, form_of(within, operators, index, role)};
        });
}
// dc3ee031-e752-4420-a3e8-610face05838 end

// -------------------------------------------------------------------
// Pass three: emission
// -------------------------------------------------------------------

/// Everything one elaboration's emission pass shares: the planned source,
/// the core arena being filled, and the symbol table that quoted
/// quote-family data is materialized into.
template <int MaxNodes, int MaxChildren, int DatumNodes, int DatumList,
          class SymbolTable>
struct emit_context {
    /// The atom-lowered source tree.
    using source_tree = lowered_tree<DatumNodes, DatumList>;
    /// One source node: the emission fold's element, paired with its plan.
    using source_node = typename source_tree::node_type;
    /// A source leaf's payload.
    using source_leaf = typename source_tree::leaf_type;
    /// A source branch.
    using source_branch = typename source_tree::branch_type;
    /// The core tree being built.
    using out_tree = core::core_tree<MaxNodes, MaxChildren>;
    /// A source branch's child-index list.
    using source_children = typename source_tree::child_list;
    /// A core branch's child-index list.
    using out_children = typename out_tree::child_list;
    /// One materialized layer: the source node with its child slots
    /// holding the children's already-emitted core indices (-1 where a
    /// child's role emits nothing). This is @c para_short's gift to the
    /// algebra — the same @c node_f template as @c source_node, at the
    /// same `R = int`, but the ints now index the core tree being built
    /// instead of the source tree being read. Emission is an int-to-int
    /// algebra: tree indices in, core indices out.
    using layer = foundation::node_f<core::core_leaf, reader::datum_branch, int,
                                     DatumList>;

    source_tree const &source; ///< What is being lowered.
    foundation::static_vector<node_plan, DatumNodes> const &plans; ///< Roles.
    SymbolTable &symbols; ///< Receives quoted `QUOTE` and `FUNCTION`.
    out_tree &out;        ///< Receives every core node emitted.
    /// Sparse synthesized initializer results, appended by parameter specs.
    /// The enclosing lambda reads these by source index while parsing syntax.
    foundation::static_vector<std::pair<int, int>, DatumNodes> initializers{};
    /// Each TAGBODY's source index and the exit-point name made for it. A GO
    /// is emitted before the TAGBODY enclosing it, so names come first.
    foundation::static_vector<std::pair<int, symbol::symbol_id>, DatumNodes>
        tagbodies{};
};

/// Appends a core leaf, surfacing a full tree as a @ref
/// foundation::parse_error rather than tripping the capacity assert.
template <class Ctx>
[[nodiscard]] constexpr auto add_leaf_checked(Ctx &ctx, core::core_leaf leaf)
    -> foundation::result<int> {
    if (ctx.out.size() >= ctx.out.capacity()) {
        return foundation::parse_error{{}, "core tree full"};
    }
    return ctx.out.add_leaf(std::move(leaf));
}

/// Appends a core branch, surfacing a full tree as a @ref
/// foundation::parse_error.
template <class Ctx>
[[nodiscard]] constexpr auto
add_branch_checked(Ctx &ctx, core::core_tag tag,
                   typename Ctx::out_children children)
    -> foundation::result<int> {
    if (ctx.out.size() >= ctx.out.capacity()) {
        return foundation::parse_error{{}, "core tree full"};
    }
    return ctx.out.add_branch(tag, std::move(children));
}

/// Emits one hermetic pair.
template <class Ctx>
[[nodiscard]] constexpr auto make_pair(Ctx &ctx, int car, int cdr)
    -> foundation::result<int> {
    typename Ctx::out_children pair;
    pair.push_back(car);
    pair.push_back(cdr);
    return add_branch_checked(ctx, core::core_tag{core::core_cons{}},
                              std::move(pair));
}

/// Collects the already-emitted core indices among @p children — the
/// materialized child slots — past the first @p skip of them.
template <class OutChildren, class EmittedChildren>
[[nodiscard]] constexpr auto collect_emitted(EmittedChildren const &children,
                                             int skip)
    -> foundation::result<OutChildren> {
    return foundation::fold_left_short(
        children | std::views::drop(skip), OutChildren{},
        [](OutChildren collected,
           int child) -> foundation::result<OutChildren> {
            if (child < 0) {
                return collected;
            }
            if (collected.size() >= collected.capacity()) {
                return foundation::parse_error{{},
                                               "too many subforms in one form"};
            }
            collected.push_back(child);
            return collected;
        });
}

/// Emits a vector literal, whose elements have been emitted as data.
template <class Ctx, class EmittedChildren>
[[nodiscard]] constexpr auto emit_vector(Ctx &ctx,
                                         EmittedChildren const &children)
    -> foundation::result<int> {
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 0),
        [&ctx](typename Ctx::out_children elements) {
            return add_branch_checked(ctx, core::core_tag{core::core_vector{}},
                                      std::move(elements));
        });
}

/// The leaf a quoted atom denotes: a symbol becomes data rather than a
/// variable reference, and every other atom already denotes itself.
[[nodiscard]] constexpr auto quoted_image(core::core_leaf const &leaf)
    -> core::core_leaf {
    if (auto const *named = std::get_if<core::core_variable>(&leaf)) {
        return core::core_leaf{core::core_quoted_symbol{named->id}};
    }
    return leaf;
}

// f1cd911b-1555-4d82-a97f-2044cd35cbf4
/// Emits a proper list of @p elements as hermetic pairs, right to left from
/// a fresh `NIL`. An empty element list is that `NIL`.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_quoted_list(Ctx &ctx, typename Ctx::source_children const &elements)
    -> foundation::result<int> {
    return foundation::and_then(
        add_leaf_checked(ctx, core::core_leaf{core::core_nil{}}),
        [&ctx, &elements](int tail) {
            return foundation::fold_left_short(
                elements | std::views::reverse, tail,
                [&ctx](int cdr, int element) {
                    return make_pair(ctx, element, cdr);
                });
        });
}
// f1cd911b-1555-4d82-a97f-2044cd35cbf4 end

/// Emits `'x` or `#'x` appearing inside quoted data as the two-element list
/// it denotes.
///
/// ANSI specifies both representations — `'x` is `(quote x)` (2.4.6) and
/// `#'x` is `(function x)` (2.4.8.2) — so materializing them is reading the
/// standard, not inventing a convention. The operator has to be interned
/// here because the reader never spelled it: `'x` is a branch tag, not a
/// token, so nothing put `QUOTE` in the table.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_quoted_operator(Ctx &ctx, typename Ctx::source_children const &children,
                     std::string_view name) -> foundation::result<int> {
    return foundation::and_then(
        intern_checked(ctx.symbols, name),
        [&ctx, &children](symbol::symbol_id operator_id) {
            return foundation::and_then(
                add_leaf_checked(ctx, core::core_leaf{core::core_quoted_symbol{
                                          operator_id}}),
                [&ctx, &children](int head) {
                    return foundation::and_then(
                        add_leaf_checked(ctx,
                                         core::core_leaf{core::core_nil{}}),
                        [&ctx, &children, head](int tail) {
                            return foundation::and_then(
                                make_pair(ctx, children[0], tail),
                                [&ctx, head](int rest) {
                                    return make_pair(ctx, head, rest);
                                });
                        });
                });
        });
}

template <class Ctx>
[[nodiscard]] constexpr auto emit_quoted(Ctx &ctx,
                                         typename Ctx::layer const &node)
    -> foundation::result<int> {
    if (auto const *payload = std::get_if<typename Ctx::source_leaf>(&node)) {
        return add_leaf_checked(ctx, quoted_image(*payload));
    }
    auto const &branch = std::get<typename Ctx::source_branch>(node);
    switch (branch.tag) {
    case reader::datum_branch::list:
        return emit_quoted_list(ctx, branch.children);
    case reader::datum_branch::dotted_list:
        return foundation::fold_left_short(
            branch.children | std::views::take(branch.children.size() - 1) |
                std::views::reverse,
            branch.children[branch.children.size() - 1],
            [&ctx](int tail, int element) {
                return make_pair(ctx, element, tail);
            });
    case reader::datum_branch::quote:
        return emit_quoted_operator(ctx, branch.children, "QUOTE");
    case reader::datum_branch::function:
        return emit_quoted_operator(ctx, branch.children, "FUNCTION");
    case reader::datum_branch::vector:
        return emit_vector(ctx, branch.children);
    case reader::datum_branch::backquote:
    case reader::datum_branch::unquote:
    case reader::datum_branch::unquote_splice:
        // The representation of a backquote form is implementation-defined
        // (ANSI 2.4.6.1), so it is the macroexpander's to choose, not this
        // pass's to guess.
        return foundation::parse_error{
            {}, "backquote is not yet supported as data"};
    }
    return foundation::parse_error{{}, "unsupported quoted datum"};
}

/// Emits `(if test then)` or `(if test then else)`.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_conditional(Ctx &ctx, typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() < 3 || children.size() > 4) {
        return foundation::parse_error{
            {}, "if takes a test, a then form, and an optional else form"};
    }
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 1),
        [&ctx](typename Ctx::out_children arms) {
            return add_branch_checked(ctx, core::core_tag{core::core_if{}},
                                      std::move(arms));
        });
}

/// Emits `(progn form...)`; the empty sequence is `NIL`.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_sequence(Ctx &ctx, typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() == 1) {
        return add_leaf_checked(ctx, core::core_leaf{core::core_nil{}});
    }
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 1),
        [&ctx](typename Ctx::out_children body) {
            return add_branch_checked(ctx, core::core_tag{core::core_progn{}},
                                      std::move(body));
        });
}

/// Emits an ordinary call. The callee is a symbol resolved in the function
/// namespace, so it travels in the tag rather than as a child (Lisp-2).
template <class Ctx>
[[nodiscard]] constexpr auto
emit_call(Ctx &ctx, typename Ctx::source_children const &source_children,
          typename Ctx::source_children const &children)
    -> foundation::result<int> {
    // The callee is read as syntax — a name, not a subexpression — so it
    // comes from the source child list, not the materialized one. This is
    // the read that makes emission a paramorphism rather than a plain
    // catamorphism.
    auto const callee = head_symbol(ctx.source, source_children);
    if (!callee.valid() && !source_children.empty() &&
        !ctx.source.is_leaf(source_children[0]) &&
        ctx.plans[source_children[0]].form == form_kind::lambda) {
        return foundation::and_then(
            collect_emitted<typename Ctx::out_children>(children, 0),
            [&ctx](typename Ctx::out_children operands) {
                return add_branch_checked(ctx,
                                          core::core_tag{core::core_invoke{}},
                                          std::move(operands));
            });
    }
    if (!callee.valid()) {
        return foundation::parse_error{
            {}, "the head of a form must name a function"};
    }
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 1),
        [&ctx, callee](typename Ctx::out_children arguments) {
            return add_branch_checked(ctx,
                                      core::core_tag{core::core_call{callee}},
                                      std::move(arguments));
        });
}

/// Returns the symbol the source leaf at @p index names, or the invalid id
/// if that node is not a symbol.
///
/// The atom pass read every symbol in value position as a
/// @ref core::core_variable, so this is where a *name* — a block's, a
/// function's, a parameter's — is recovered. `NIL` and `T` became constants
/// there and so are not variable names here; @ref symbol_name_at recovers
/// them where any symbol may appear, such as a block name.
template <class Ctx>
[[nodiscard]] constexpr auto name_at(Ctx const &ctx, int index)
    -> symbol::symbol_id {
    if (!ctx.source.is_leaf(index)) {
        return symbol::symbol_id{};
    }
    auto const *named =
        std::get_if<core::core_variable>(&ctx.source.leaf(index));
    return named ? named->id : symbol::symbol_id{};
}

// 35ba1c34-2b0a-45ef-b849-d19b54b13052
// 884459e1-a7f4-4807-812d-282564d677a2
/// Parsing state for the ordered sections of an ordinary lambda list.
enum class parameter_phase {
    required,
    optional,
    rest_name,
    after_rest,
    keyword,
    after_allow,
    auxiliary
};

template <class Children>
struct parsed_parameters {
    core::core_lambda lambda{};
    Children initializers{};
    foundation::static_vector<symbol::symbol_id, 2 * core::max_lambda_params>
        names{};
    parameter_phase phase = parameter_phase::required;
};

/// Registers a bindable name; AUX may shadow an earlier binding.
template <class Ctx, class Params>
[[nodiscard]] constexpr auto register_parameter(Ctx const &ctx, Params &params,
                                                symbol::symbol_id name,
                                                bool shadow = false)
    -> foundation::result<symbol::symbol_id> {
    if (!name.valid() || ctx.symbols.name(name).starts_with('&')) {
        return foundation::parse_error{{},
                                       "a parameter must be a variable name"};
    }
    if (!shadow &&
        std::ranges::find(params.names, name) != params.names.end()) {
        return foundation::parse_error{{}, "duplicate parameter name"};
    }
    if (params.names.size() >= params.names.capacity()) {
        return foundation::parse_error{{}, "too many parameter bindings"};
    }
    params.names.push_back(name);
    return name;
}

// 13d9ea18-4fd9-40b8-a138-1f0d1f152fa2
/// The symbol at @p index where any symbol may appear, including NIL, T and
/// keywords: an explicit keyword parameter name, or a block name.
template <class Ctx>
[[nodiscard]] constexpr auto symbol_name_at(Ctx const &ctx, int index)
    -> symbol::symbol_id {
    if (!ctx.source.is_leaf(index)) {
        return {};
    }
    auto const &leaf = ctx.source.leaf(index);
    if (auto const *key = std::get_if<core::core_keyword>(&leaf)) {
        return key->id;
    }
    if (std::holds_alternative<core::core_nil>(leaf)) {
        return find_or_invalid(ctx.symbols, "NIL");
    }
    if (std::holds_alternative<core::core_t>(leaf)) {
        return find_or_invalid(ctx.symbols, "T");
    }
    return name_at(ctx, index);
}
// 13d9ea18-4fd9-40b8-a138-1f0d1f152fa2 end

/// Parses one initialized binding; the role pass already emitted its init form.
template <class Ctx, class Params>
[[nodiscard]] constexpr auto
read_initialized_parameter(Ctx const &ctx, Params params, int child,
                           core::parameter_kind kind)
    -> foundation::result<Params> {
    auto name = name_at(ctx, child);
    symbol::symbol_id supplied{};
    symbol::symbol_id keyword{};
    int initializer = -1;
    if (!ctx.source.is_leaf(child)) {
        auto const &spec = ctx.source.branch(child);
        int const max_parts = kind == core::parameter_kind::auxiliary ? 2 : 3;
        if (spec.tag != reader::datum_branch::list || spec.children.empty() ||
            spec.children.size() > max_parts) {
            return foundation::parse_error{{},
                                           "malformed parameter specification"};
        }
        name = name_at(ctx, spec.children[0]);
        if (kind == core::parameter_kind::keyword &&
            !ctx.source.is_leaf(spec.children[0])) {
            auto const &pair = ctx.source.branch(spec.children[0]);
            if (pair.tag != reader::datum_branch::list ||
                pair.children.size() != 2) {
                return foundation::parse_error{{},
                                               "malformed keyword name pair"};
            }
            keyword = symbol_name_at(ctx, pair.children[0]);
            name = name_at(ctx, pair.children[1]);
            if (!keyword.valid()) {
                return foundation::parse_error{
                    {}, "a keyword name must be a symbol"};
            }
        }
        if (spec.children.size() == 3) {
            supplied = name_at(ctx, spec.children[2]);
            if (!supplied.valid()) {
                return foundation::parse_error{{}, "invalid supplied-p name"};
            }
        }
        if (spec.children.size() >= 2) {
            auto const found = std::ranges::find(ctx.initializers, child,
                                                 &std::pair<int, int>::first);
            if (found == ctx.initializers.end() || found->second < 0) {
                return foundation::parse_error{{},
                                               "missing parameter initializer"};
            }
            if (params.initializers.size() >=
                params.initializers.capacity() - 1) {
                return foundation::parse_error{
                    {}, "too many parameter initializers"};
            }
            initializer = params.initializers.size();
            params.initializers.push_back(found->second);
        }
    }
    return foundation::and_then(
        register_parameter(ctx, params, name,
                           kind == core::parameter_kind::auxiliary),
        [&](symbol::symbol_id registered) -> foundation::result<Params> {
            auto const flag =
                supplied.valid()
                    ? register_parameter(ctx, params, supplied)
                    : foundation::result<symbol::symbol_id>{supplied};
            return foundation::and_then(flag, [&](symbol::symbol_id flag_name) {
                auto const external =
                    kind == core::parameter_kind::keyword && !keyword.valid()
                        ? intern_checked(
                              ctx.symbols,
                              std::string{":"} +
                                  std::string{ctx.symbols.name(registered)})
                        : foundation::result<symbol::symbol_id>{keyword};
                return foundation::and_then(
                    external,
                    [&](symbol::symbol_id external_name)
                        -> foundation::result<Params> {
                        if (kind == core::parameter_kind::keyword &&
                            std::ranges::any_of(
                                params.lambda.bindings, [&](auto const &p) {
                                    return p.kind ==
                                               core::parameter_kind::keyword &&
                                           p.keyword == external_name;
                                })) {
                            return foundation::parse_error{
                                {}, "duplicate keyword parameter name"};
                        }
                        params.lambda.bindings.push_back(core::lambda_parameter{
                            registered, flag_name, initializer, kind,
                            external_name});
                        if (kind == core::parameter_kind::optional) {
                            ++params.lambda.optional_count;
                        }
                        return params;
                    });
            });
        });
}

/// Reads one lambda-list marker, checking section order.
template <class Params>
[[nodiscard]] constexpr auto read_parameter_marker(Params params,
                                                   std::string_view keyword)
    -> foundation::result<Params> {
    auto const phase = params.phase;
    if (keyword == "&OPTIONAL" && phase == parameter_phase::required) {
        params.phase = parameter_phase::optional;
    } else if (keyword == "&REST" && (phase == parameter_phase::required ||
                                      phase == parameter_phase::optional)) {
        params.phase = parameter_phase::rest_name;
    } else if (keyword == "&KEY" && (phase == parameter_phase::required ||
                                     phase == parameter_phase::optional ||
                                     phase == parameter_phase::after_rest)) {
        params.phase = parameter_phase::keyword;
        params.lambda.has_key = true;
    } else if (keyword == "&ALLOW-OTHER-KEYS" &&
               phase == parameter_phase::keyword) {
        params.phase = parameter_phase::after_allow;
        params.lambda.allow_other_keys = true;
    } else if (keyword == "&AUX" && phase != parameter_phase::rest_name &&
               phase != parameter_phase::auxiliary) {
        params.phase = parameter_phase::auxiliary;
    } else {
        return foundation::parse_error{
            {}, "misplaced or unsupported lambda-list keyword"};
    }
    return params;
}

/// Names are syntax; synthesized init forms remain ordinary core children.
template <class Ctx>
[[nodiscard]] constexpr auto read_lambda_list(Ctx const &ctx, int index)
    -> foundation::result<parsed_parameters<typename Ctx::out_children>> {
    using parameters = parsed_parameters<typename Ctx::out_children>;
    if (ctx.source.is_leaf(index) &&
        std::holds_alternative<core::core_nil>(ctx.source.leaf(index))) {
        return parameters{};
    }
    if (ctx.source.is_leaf(index) ||
        ctx.source.branch(index).tag != reader::datum_branch::list) {
        return foundation::parse_error{{},
                                       "a lambda list must be a proper list"};
    }
    auto const parsed = foundation::fold_left_short(
        ctx.source.branch(index).children, parameters{},
        [&ctx](parameters params, int child) -> foundation::result<parameters> {
            auto const name = name_at(ctx, child);
            if (name.valid() && ctx.symbols.name(name).starts_with('&')) {
                return read_parameter_marker(std::move(params),
                                             ctx.symbols.name(name));
            }
            if (params.lambda.params.size() + params.lambda.bindings.size() +
                    (params.lambda.rest.valid() ? 1 : 0) >=
                core::max_lambda_params) {
                return foundation::parse_error{{}, "too many parameters"};
            }
            if (params.phase == parameter_phase::optional ||
                params.phase == parameter_phase::keyword ||
                params.phase == parameter_phase::auxiliary) {
                auto const kind = params.phase == parameter_phase::optional
                                      ? core::parameter_kind::optional
                                  : params.phase == parameter_phase::keyword
                                      ? core::parameter_kind::keyword
                                      : core::parameter_kind::auxiliary;
                return read_initialized_parameter(ctx, std::move(params), child,
                                                  kind);
            }
            if (params.phase == parameter_phase::after_rest ||
                params.phase == parameter_phase::after_allow) {
                return foundation::parse_error{
                    {},
                    "unexpected parameter after rest name or allow-other-keys"};
            }
            return foundation::fmap(
                [&](symbol::symbol_id registered) {
                    if (params.phase == parameter_phase::rest_name) {
                        params.lambda.rest = registered;
                        params.phase = parameter_phase::after_rest;
                    } else {
                        params.lambda.params.push_back(registered);
                    }
                    return params;
                },
                register_parameter(ctx, params, name));
        });
    return foundation::and_then(
        parsed, [](parameters params) -> foundation::result<parameters> {
            if (params.phase == parameter_phase::rest_name) {
                return foundation::parse_error{{},
                                               "missing rest parameter name"};
            }
            return params;
        });
}
// 884459e1-a7f4-4807-812d-282564d677a2 end
// 35ba1c34-2b0a-45ef-b849-d19b54b13052 end

// e7f82659-b888-41bb-a9ac-2ad3d775ca8a
using special_names =
    foundation::static_vector<symbol::symbol_id, core::max_lambda_params * 2>;

template <class Ctx>
[[nodiscard]] constexpr auto is_declaration(Ctx const &ctx, int index) -> bool {
    return !ctx.source.is_leaf(index) &&
           ctx.plans[index].form == form_kind::declaration;
}

template <class Ctx>
[[nodiscard]] constexpr auto
body_declarations(Ctx const &ctx, typename Ctx::source_children const &children,
                  int skip) -> foundation::result<special_names> {
    auto const declarations =
        children | std::views::drop(skip) |
        std::views::take_while([&](int i) { return is_declaration(ctx, i); });
    return foundation::fold_left_short(
        declarations, special_names{},
        [&](special_names names,
            int index) -> foundation::result<special_names> {
            auto const clauses =
                ctx.source.branch(index).children | std::views::drop(1);
            return foundation::fold_left_short(
                clauses, names,
                [&](special_names declared,
                    int clause) -> foundation::result<special_names> {
                    if (ctx.source.is_leaf(clause)) {
                        return foundation::parse_error{{},
                                                       "malformed declaration"};
                    }
                    auto const &spec = ctx.source.branch(clause);
                    if (spec.tag != reader::datum_branch::list ||
                        spec.children.empty() ||
                        name_at(ctx, spec.children[0]) !=
                            find_or_invalid(ctx.symbols, "SPECIAL")) {
                        return foundation::parse_error{
                            {}, "unsupported declaration"};
                    }
                    return foundation::fold_left_short(
                        spec.children | std::views::drop(1), declared,
                        [&](special_names result, int name_index)
                            -> foundation::result<special_names> {
                            auto const name = name_at(ctx, name_index);
                            if (!name.valid()) {
                                return foundation::parse_error{
                                    {},
                                    "special declaration requires variable "
                                    "names"};
                            }
                            if (!std::ranges::contains(result, name)) {
                                if (result.size() == result.capacity()) {
                                    return foundation::parse_error{
                                        {}, "too many special declarations"};
                                }
                                result.push_back(name);
                            }
                            return result;
                        });
                });
        });
}

template <class Ctx>
[[nodiscard]] constexpr auto classify_bindings(Ctx const &ctx,
                                               core::core_lambda lambda,
                                               special_names declarations)
    -> core::core_lambda {
    lambda.declarations = std::move(declarations);
    auto const classify = [&](special_names names, symbol::symbol_id name) {
        if (name.valid() && !std::ranges::contains(names, name) &&
            (ctx.symbols.is_special(name) ||
             std::ranges::contains(lambda.declarations, name))) {
            names.push_back(name);
        }
        return names;
    };
    lambda.specials =
        std::ranges::fold_left(lambda.params, special_names{}, classify);
    lambda.specials = classify(std::move(lambda.specials), lambda.rest);
    lambda.specials = std::ranges::fold_left(
        lambda.bindings, std::move(lambda.specials),
        [&](special_names names, core::lambda_parameter const &p) {
            return classify(classify(std::move(names), p.name), p.supplied);
        });
    return lambda;
}

/// Validate the declaration's body position before omitting its runtime node.
template <class Ctx>
[[nodiscard]] constexpr auto emit_declaration(Ctx const &ctx, int index)
    -> foundation::result<int> {
    auto const link = ctx.source.link(index);
    if (link.parent < 0) {
        return foundation::parse_error{
            {}, "declare is only valid at the start of a body"};
    }
    auto const parent = ctx.plans[link.parent].form;
    int const start = parent == form_kind::definition ? 3 : 2;
    bool const body = parent == form_kind::definition ||
                      parent == form_kind::lambda ||
                      parent == form_kind::parallel_bindings ||
                      parent == form_kind::sequential_bindings;
    auto const &siblings = ctx.source.branch(link.parent).children;
    if (!body || link.ordinal < start ||
        !std::ranges::all_of(
            siblings | std::views::drop(start) |
                std::views::take(link.ordinal - start),
            [&](int i) { return is_declaration(ctx, i); })) {
        return foundation::parse_error{
            {}, "declare is only valid at the start of a body"};
    }
    return foundation::fmap([](special_names const &) { return -1; },
                            body_declarations(ctx, siblings, start));
}

// e7f82659-b888-41bb-a9ac-2ad3d775ca8a end

/// Appends the body after the explicit init forms in the lambda's child list.
template <class Ctx>
[[nodiscard]] constexpr auto emit_parameterized_body(
    Ctx &ctx, parsed_parameters<typename Ctx::out_children> params, int body,
    typename Ctx::source_children const &source_children, int skip)
    -> foundation::result<int> {
    return foundation::and_then(
        body_declarations(ctx, source_children, skip),
        [&](special_names names) {
            params.lambda =
                classify_bindings(ctx, params.lambda, std::move(names));
            params.initializers.push_back(body);
            return add_branch_checked(ctx, core::core_tag{params.lambda},
                                      std::move(params.initializers));
        });
}

/// Emits a branch with exactly one child.
template <class Ctx>
[[nodiscard]] constexpr auto emit_wrapper(Ctx &ctx, core::core_tag tag,
                                          int child)
    -> foundation::result<int> {
    typename Ctx::out_children one;
    one.push_back(child);
    return add_branch_checked(ctx, std::move(tag), std::move(one));
}

/// Emits `(block name form...)`.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_named_block(Ctx &ctx, typename Ctx::source_children const &children,
                 int skip, symbol::symbol_id name) -> foundation::result<int> {
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, skip),
        [&ctx, name](typename Ctx::out_children body) {
            return add_branch_checked(
                ctx, core::core_tag{core::core_block{name}}, std::move(body));
        });
}

// d398d3f2-8862-4663-9e03-28262372feae
/// Emits `(defun name (parameter...) form...)`.
///
/// Three nodes, and the nesting is the whole of what `defun` means: the body
/// goes inside a @ref core::core_block named for the function, which is the
/// implicit block ANSI 3.1.2.1.2.2 requires and which is what makes
/// `return-from` usable in a function body without a `block` of its own; the
/// block goes inside a @ref core::core_lambda, which binds the parameters;
/// and the lambda goes inside a @ref core::core_defun, which puts it in the
/// symbol's function slot.
///
/// Nothing here captures the function under its own name, and that is the
/// point. The recursive call in the body is an ordinary
/// @ref core::core_call, which the machine resolves through the function
/// slot at the moment of the call — so a body that names itself finds the
/// definition being installed. That is DIV-0009 closed.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_definition(Ctx &ctx, typename Ctx::source_children const &source_children,
                typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() < 3) {
        return foundation::parse_error{
            {}, "defun takes a name, a lambda list, and a body"};
    }
    auto const name = name_at(ctx, source_children[1]);
    if (!name.valid()) {
        return foundation::parse_error{{}, "a function name must be a symbol"};
    }
    return foundation::and_then(
        read_lambda_list(ctx, source_children[2]),
        [&ctx, &children, &source_children,
         name](parsed_parameters<typename Ctx::out_children> const &params) {
            return foundation::and_then(
                emit_named_block(ctx, children, 3, name),
                [&ctx, &params, &source_children, name](int body) {
                    return foundation::and_then(
                        emit_parameterized_body(ctx, params, body,
                                                source_children, 3),
                        [&ctx, name](int function) {
                            return emit_wrapper(
                                ctx, core::core_tag{core::core_defun{name}},
                                function);
                        });
                });
        });
}
// d398d3f2-8862-4663-9e03-28262372feae end

// 50138b42-e420-48f2-8619-2900be92715c
/// Emits a lambda from syntax read by the same parameter parser as DEFUN.
/// The paramorphism supplies the lambda list as syntax and the body as results.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_lambda(Ctx &ctx, typename Ctx::source_children const &source_children,
            typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() < 2) {
        return foundation::parse_error{{},
                                       "lambda takes a lambda list and a body"};
    }
    return foundation::and_then(
        read_lambda_list(ctx, source_children[1]),
        [&ctx, &children, &source_children](
            parsed_parameters<typename Ctx::out_children> const &params) {
            return foundation::and_then(
                collect_emitted<typename Ctx::out_children>(children, 2),
                [&ctx, &params,
                 &source_children](typename Ctx::out_children body) {
                    return foundation::and_then(
                        add_branch_checked(ctx,
                                           core::core_tag{core::core_progn{}},
                                           std::move(body)),
                        [&ctx, &params, &source_children](int sequence) {
                            return emit_parameterized_body(
                                ctx, params, sequence, source_children, 2);
                        });
                });
        });
}
// 50138b42-e420-48f2-8619-2900be92715c end

// f1012fb6-74ae-42be-b676-32575806d919
/// Local binding syntax, paired with its synthesized initializer indices.
template <class Children>
struct local_bindings {
    foundation::static_vector<symbol::symbol_id, core::max_lambda_params>
        names{};
    Children initializers{};
};

template <class Ctx>
[[nodiscard]] constexpr auto read_local_bindings(Ctx const &ctx, int index,
                                                 bool sequential)
    -> foundation::result<local_bindings<typename Ctx::out_children>> {
    using bindings = local_bindings<typename Ctx::out_children>;
    if (ctx.source.is_leaf(index) &&
        std::holds_alternative<core::core_nil>(ctx.source.leaf(index))) {
        return bindings{};
    }
    if (ctx.source.is_leaf(index) ||
        ctx.source.branch(index).tag != reader::datum_branch::list) {
        return foundation::parse_error{{}, "local bindings must be a list"};
    }
    return foundation::fold_left_short(
        ctx.source.branch(index).children, bindings{},
        [&](bindings result, int child) -> foundation::result<bindings> {
            auto name = name_at(ctx, child);
            if (!ctx.source.is_leaf(child)) {
                auto const &spec = ctx.source.branch(child);
                if (spec.tag != reader::datum_branch::list ||
                    spec.children.empty() || spec.children.size() > 2) {
                    return foundation::parse_error{{},
                                                   "malformed local binding"};
                }
                name = name_at(ctx, spec.children[0]);
            }
            if (!name.valid()) {
                return foundation::parse_error{
                    {}, "a local variable must be a variable name"};
            }
            if (!sequential &&
                std::ranges::find(result.names, name) != result.names.end()) {
                return foundation::parse_error{{},
                                               "duplicate local variable name"};
            }
            if (result.names.size() >= result.names.capacity() ||
                result.initializers.size() >=
                    result.initializers.capacity() - 1) {
                return foundation::parse_error{{}, "too many local bindings"};
            }
            auto const init = std::ranges::find(ctx.initializers, child,
                                                &std::pair<int, int>::first);
            if (init == ctx.initializers.end() || init->second < 0) {
                return foundation::parse_error{{}, "missing local initializer"};
            }
            result.names.push_back(name);
            result.initializers.push_back(init->second);
            return result;
        });
}

/// LET uses arguments evaluated in the caller's scope; LET* uses aux bindings.
/// The parallel call keeps its callable last so init leaves precede body
/// leaves.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_local_bindings(Ctx &ctx,
                    typename Ctx::source_children const &source_children,
                    typename Ctx::source_children const &children,
                    bool sequential) -> foundation::result<int> {
    if (source_children.size() < 2) {
        return foundation::parse_error{{}, "let takes a binding list"};
    }
    return foundation::and_then(
        read_local_bindings(ctx, source_children[1], sequential),
        [&](local_bindings<typename Ctx::out_children> bindings) {
            return foundation::and_then(
                collect_emitted<typename Ctx::out_children>(children, 2),
                [&](typename Ctx::out_children body) {
                    return foundation::and_then(
                        add_branch_checked(ctx,
                                           core::core_tag{core::core_progn{}},
                                           std::move(body)),
                        [&](int sequence) -> foundation::result<int> {
                            core::core_lambda lambda;
                            typename Ctx::out_children lambda_children;
                            if (sequential) {
                                lambda = std::ranges::fold_left(
                                    bindings.names, core::core_lambda{},
                                    [](core::core_lambda tag,
                                       symbol::symbol_id name) {
                                        int const ordinal = tag.bindings.size();
                                        tag.bindings.push_back(
                                            core::lambda_parameter{
                                                name,
                                                {},
                                                ordinal,
                                                core::parameter_kind::auxiliary,
                                                {}});
                                        return tag;
                                    });
                                lambda_children = bindings.initializers;
                            } else {
                                lambda.params = bindings.names;
                            }
                            auto const declared =
                                body_declarations(ctx, source_children, 2);
                            if (!declared.has_value()) {
                                return foundation::result<int>{
                                    declared.error()};
                            }
                            lambda = classify_bindings(ctx, lambda,
                                                       declared.value());
                            lambda_children.push_back(sequence);
                            return foundation::and_then(
                                add_branch_checked(ctx, core::core_tag{lambda},
                                                   std::move(lambda_children)),
                                [&](int function) {
                                    typename Ctx::out_children call =
                                        sequential
                                            ? typename Ctx::out_children{}
                                            : bindings.initializers;
                                    call.push_back(function);
                                    return add_branch_checked(
                                        ctx,
                                        core::core_tag{
                                            core::core_invoke{!sequential}},
                                        std::move(call));
                                });
                        });
                });
        });
}

/// Each SETQ pair becomes one assignment, sequenced for the final value.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_assignments(Ctx &ctx, typename Ctx::source_children const &source_children,
                 typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (source_children.size() % 2 == 0) {
        return foundation::parse_error{{}, "setq takes name/value pairs"};
    }
    auto const pairs = std::views::zip(source_children, children) |
                       std::views::drop(1) | std::views::chunk(2);
    auto const assignments = foundation::fold_left_short(
        pairs, typename Ctx::out_children{},
        [&](typename Ctx::out_children result, auto const &pair)
            -> foundation::result<typename Ctx::out_children> {
            auto const name = name_at(ctx, std::get<0>(*pair.begin()));
            int const expression = std::get<1>(*std::next(pair.begin()));
            if (!name.valid() || expression < 0) {
                return foundation::parse_error{{},
                                               "setq requires a variable name"};
            }
            if (result.size() >= result.capacity()) {
                return foundation::parse_error{{}, "too many assignments"};
            }
            return foundation::fmap(
                [&](int assignment) {
                    result.push_back(assignment);
                    return result;
                },
                emit_wrapper(ctx, core::core_tag{core::core_assign{name}},
                             expression));
        });
    return foundation::and_then(
        assignments, [&](typename Ctx::out_children result) {
            return add_branch_checked(ctx, core::core_tag{core::core_progn{}},
                                      std::move(result));
        });
}
// f1012fb6-74ae-42be-b676-32575806d919 end

template <class Ctx>
[[nodiscard]] constexpr auto
emit_variable_definition(Ctx &ctx, typename Ctx::source_children const &syntax,
                         typename Ctx::source_children const &children)
    -> foundation::result<int> {
    bool const always =
        name_at(ctx, syntax[0]) == find_or_invalid(ctx.symbols, "DEFPARAMETER");
    if (syntax.size() < (always ? 3 : 2) || syntax.size() > 4) {
        return foundation::parse_error{{}, "malformed variable definition"};
    }
    auto const name = name_at(ctx, syntax[1]);
    if (!name.valid()) {
        return foundation::parse_error{
            {}, "variable definition requires a variable name"};
    }
    if (syntax.size() == 4 && (!ctx.source.is_leaf(syntax[3]) ||
                               !std::holds_alternative<core::core_string>(
                                   ctx.source.leaf(syntax[3])))) {
        return foundation::parse_error{
            {}, "variable documentation must be a string"};
    }
    typename Ctx::out_children initializer;
    if (syntax.size() >= 3) {
        initializer.push_back(children[2]);
    }
    return add_branch_checked(ctx,
                              core::core_tag{core::core_defvar{name, always}},
                              std::move(initializer));
}

/// Emits `(block name form...)`, the source form.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_block(Ctx &ctx, typename Ctx::source_children const &source_children,
           typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() < 2) {
        return foundation::parse_error{{}, "block takes a name and a body"};
    }
    auto const name = symbol_name_at(ctx, source_children[1]);
    if (!name.valid()) {
        return foundation::parse_error{{}, "a block name must be a symbol"};
    }
    return emit_named_block(ctx, children, 2, name);
}

/// Emits `(return-from name)` or `(return-from name value)`.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_block_exit(Ctx &ctx, typename Ctx::source_children const &source_children,
                typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() < 2 || children.size() > 3) {
        return foundation::parse_error{
            {}, "return-from takes a block name and an optional value"};
    }
    auto const name = symbol_name_at(ctx, source_children[1]);
    if (!name.valid()) {
        return foundation::parse_error{{}, "a block name must be a symbol"};
    }
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 2),
        [&ctx, name](typename Ctx::out_children carried) {
            return add_branch_checked(
                ctx, core::core_tag{core::core_return_from{name}},
                std::move(carried));
        });
}

// 0a703dfc-5362-49b6-b5ea-9e2a92f3d183
/// A tag as GO compares it: an integer, a symbol, or not a tag at all.
using go_tag = std::variant<std::monostate, int, symbol::symbol_id>;

/// Reads the tag at @p index.
template <class Ctx>
[[nodiscard]] constexpr auto go_tag_at(Ctx const &ctx, int index) -> go_tag {
    if (!is_go_tag(ctx.source, index)) {
        return {};
    }
    if (!ctx.source.is_leaf(index)) {
        return find_or_invalid(ctx.symbols, "NIL");
    }
    if (auto const *number =
            std::get_if<core::core_fixnum>(&ctx.source.leaf(index))) {
        return number->value;
    }
    return symbol_name_at(ctx, index);
}

/// Makes each TAGBODY in @p plans an uninterned exit-point name.
template <class Ctx>
[[nodiscard]] constexpr auto name_tagbodies(Ctx &ctx)
    -> foundation::result<int> {
    return foundation::fold_left_short(
        ctx.plans | std::views::enumerate, 0,
        [&ctx](int count, auto const &entry) -> foundation::result<int> {
            auto const &[index, plan] = entry;
            if (plan.form != form_kind::tagged_body) {
                return count;
            }
            if (ctx.symbols.size() >= ctx.symbols.capacity()) {
                return foundation::parse_error{{}, "symbol table full"};
            }
            ctx.tagbodies.push_back(
                {static_cast<int>(index), ctx.symbols.make_uninterned("")});
            return count + 1;
        });
}

/// Emits `(tagbody {tag | statement}...)`. Tags emit nothing, so the
/// statements are the children that did.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_tagbody(Ctx &ctx, int index,
             typename Ctx::source_children const &source_children,
             typename Ctx::source_children const &children)
    -> foundation::result<int> {
    using tag_list =
        foundation::static_vector<go_tag,
                                  (typename Ctx::source_children{}).capacity()>;
    auto const tags = foundation::fold_left_short(
        source_children | std::views::drop(1), tag_list{},
        [&ctx](tag_list seen, int child) -> foundation::result<tag_list> {
            if (!is_go_tag(ctx.source, child)) {
                return seen;
            }
            auto const tag = go_tag_at(ctx, child);
            if (std::ranges::contains(seen, tag)) {
                return foundation::parse_error{{}, "duplicate tagbody tag"};
            }
            seen.push_back(tag);
            return seen;
        });
    return foundation::and_then(tags, [&](tag_list const &) {
        return foundation::and_then(
            collect_emitted<typename Ctx::out_children>(children, 1),
            [&](typename Ctx::out_children statements) {
                auto const named = std::ranges::find(
                    ctx.tagbodies, index,
                    &std::pair<int, symbol::symbol_id>::first);
                return add_branch_checked(
                    ctx, core::core_tag{core::core_tagbody{named->second}},
                    std::move(statements));
            });
    });
}

/// Emits `(go tag)` as an exit to the innermost enclosing TAGBODY with that
/// tag, carrying the number of statements before it.
///
/// The target is found by climbing the link column. Only a TAGBODY in an
/// executable position has that form in its plan, and every element of one
/// that can contain a GO is a statement, so each one met is lexically visible.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_go(Ctx &ctx, int index,
        typename Ctx::source_children const &source_children)
    -> foundation::result<int> {
    auto const tag = source_children.size() == 2
                         ? go_tag_at(ctx, source_children[1])
                         : go_tag{};
    if (std::holds_alternative<std::monostate>(tag)) {
        return foundation::parse_error{{}, "go takes a symbol or integer tag"};
    }
    auto const is_target = [&ctx, &tag](int child) {
        return go_tag_at(ctx, child) == tag;
    };
    auto const elements = [&ctx](int body) {
        return ctx.source.branch(body).children | std::views::drop(1);
    };
    int at = index;
    auto const climbed =
        foundation::trampoline(at, ctx.source.size() + 1, [&](int &node) {
            if (node == ctx.source.root()) {
                node = -1;
                return foundation::step_status::done;
            }
            node = ctx.source.link(node).parent;
            return node < 0 ||
                           (ctx.plans[node].form == form_kind::tagged_body &&
                            std::ranges::any_of(elements(node), is_target))
                       ? foundation::step_status::done
                       : foundation::step_status::running;
        });
    if (!climbed.has_value() || at < 0) {
        return foundation::parse_error{{}, "go: no visible tag of that name"};
    }
    auto const before = elements(at) | std::views::take_while([&](int child) {
                            return !is_target(child);
                        });
    auto const statements = static_cast<int>(std::ranges::count_if(
        before, [&ctx](int child) { return !is_go_tag(ctx.source, child); }));
    auto const named = std::ranges::find(
        ctx.tagbodies, at, &std::pair<int, symbol::symbol_id>::first);
    return foundation::and_then(
        add_leaf_checked(ctx, core::core_leaf{core::core_fixnum{statements}}),
        [&ctx, name = named->second](int ordinal) {
            return emit_wrapper(
                ctx, core::core_tag{core::core_return_from{name}}, ordinal);
        });
}
// 0a703dfc-5362-49b6-b5ea-9e2a92f3d183 end

/// Emits `(catch tag form...)`.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_catch(Ctx &ctx, typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() < 2) {
        return foundation::parse_error{{}, "catch takes a tag and a body"};
    }
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 2),
        [&](typename Ctx::out_children body) {
            return foundation::and_then(
                add_branch_checked(ctx, core::core_tag{core::core_progn{}},
                                   std::move(body)),
                [&](int sequence) {
                    typename Ctx::out_children parts;
                    parts.push_back(children[1]);
                    parts.push_back(sequence);
                    return add_branch_checked(
                        ctx, core::core_tag{core::core_catch{}},
                        std::move(parts));
                });
        });
}

/// Emits `(throw tag result)`.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_throw(Ctx &ctx, typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() != 3) {
        return foundation::parse_error{{}, "throw takes a tag and a result"};
    }
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 1),
        [&ctx](typename Ctx::out_children parts) {
            return add_branch_checked(ctx, core::core_tag{core::core_throw{}},
                                      std::move(parts));
        });
}

/// Emits `(multiple-value-call function form...)` as an indirect call in
/// which each form contributes all its values.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_value_spreading_call(Ctx &ctx,
                          typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() < 2) {
        return foundation::parse_error{
            {}, "multiple-value-call takes a function form"};
    }
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 1),
        [&ctx](typename Ctx::out_children parts) {
            return add_branch_checked(
                ctx, core::core_tag{core::core_invoke{false, true}},
                std::move(parts));
        });
}

/// Emits `(unwind-protect protected cleanup...)`.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_protection(Ctx &ctx, typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.size() < 2) {
        // ANSI's grammar is `unwind-protect protected-form cleanup-form*`:
        // no cleanup at all is legal, no protected form is not.
        return foundation::parse_error{
            {}, "unwind-protect takes a protected form and cleanup forms"};
    }
    return foundation::and_then(
        collect_emitted<typename Ctx::out_children>(children, 1),
        [&ctx](typename Ctx::out_children forms) {
            return add_branch_checked(
                ctx, core::core_tag{core::core_unwind_protect{}},
                std::move(forms));
        });
}

/// Emits a parenthesized form in an expression position.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_compound(Ctx &ctx, int index, node_plan const &plan,
              typename Ctx::source_children const &source_children,
              typename Ctx::source_children const &children)
    -> foundation::result<int> {
    if (children.empty()) {
        return add_leaf_checked(ctx, core::core_leaf{core::core_nil{}});
    }
    switch (plan.form) {
    case form_kind::declaration:
        return foundation::parse_error{{}, "misplaced declaration"};
    case form_kind::variable_definition:
        return emit_variable_definition(ctx, source_children, children);
    case form_kind::parallel_bindings:
        return emit_local_bindings(ctx, source_children, children, false);
    case form_kind::sequential_bindings:
        return emit_local_bindings(ctx, source_children, children, true);
    case form_kind::assignment:
        return emit_assignments(ctx, source_children, children);
    case form_kind::lambda:
        return emit_lambda(ctx, source_children, children);
    case form_kind::function:
        if (children.size() != 2) {
            return foundation::parse_error{
                {}, "function takes exactly one argument"};
        }
        return children[1];
    case form_kind::quotation:
        if (children.size() != 2) {
            return foundation::parse_error{{},
                                           "quote takes exactly one argument"};
        }
        // The quoted datum is the whole of the form's core; `quote` itself
        // emits nothing (decision D18: no node kind for what a node kind
        // would only pass through).
        return children[1];
    case form_kind::conditional:
        return emit_conditional(ctx, children);
    case form_kind::sequence:
        return emit_sequence(ctx, children);
    case form_kind::definition:
        return emit_definition(ctx, source_children, children);
    case form_kind::named_block:
        return emit_block(ctx, source_children, children);
    case form_kind::block_exit:
        return emit_block_exit(ctx, source_children, children);
    case form_kind::protection:
        return emit_protection(ctx, children);
    case form_kind::dynamic_catch:
        return emit_catch(ctx, children);
    case form_kind::dynamic_throw:
        return emit_throw(ctx, children);
    case form_kind::tagged_body:
        return emit_tagbody(ctx, index, source_children, children);
    case form_kind::tag_transfer:
        return emit_go(ctx, index, source_children);
    case form_kind::value_spreading_call:
        return emit_value_spreading_call(ctx, children);
    case form_kind::call:
        return emit_call(ctx, source_children, children);
    }
    return foundation::parse_error{{}, "unsupported form"};
}

template <class Ctx>
[[nodiscard]] constexpr auto
emit_evaluated(Ctx &ctx, typename Ctx::source_tree const &tree, int index,
               typename Ctx::layer const &node, node_plan const &plan)
    -> foundation::result<int> {
    if (auto const *payload = std::get_if<typename Ctx::source_leaf>(&node)) {
        return add_leaf_checked(ctx, *payload);
    }
    auto const &branch = std::get<typename Ctx::source_branch>(node);
    switch (branch.tag) {
    case reader::datum_branch::list:
        return emit_compound(ctx, index, plan, tree.branch(index).children,
                             branch.children);
    case reader::datum_branch::quote:
        return branch.children[0];
    case reader::datum_branch::dotted_list:
        return foundation::parse_error{{}, "dotted form is not executable"};
    case reader::datum_branch::vector:
        // A vector literal evaluates to itself: its elements are data.
        return emit_vector(ctx, branch.children);
    case reader::datum_branch::function:
        return branch.children[0];
    case reader::datum_branch::backquote:
    case reader::datum_branch::unquote:
    case reader::datum_branch::unquote_splice:
        return foundation::parse_error{{}, "backquote is not yet executable"};
    }
    return foundation::parse_error{{}, "unsupported form"};
}

/// The emission algebra, one node per application: emits the core for
/// the materialized layer @p node, which plays the role its plan gave
/// it, and returns where it landed — that return value is what fills
/// the next layer's child slot.
///
/// Every arm returns exactly one carrier value, including the two that
/// emit nothing (-1), because one-value-per-node is what keeps a child
/// slot meaning "my child's core index" and nothing else. The paramorph
/// carries the column; the algebra never sees it.
template <class Ctx>
[[nodiscard]] constexpr auto
emit_node(Ctx &ctx, typename Ctx::source_tree const &tree, int index,
          typename Ctx::layer const &node) -> foundation::result<int> {
    auto const plan = ctx.plans[index];
    if (plan.role == node_role::evaluate &&
        plan.form == form_kind::declaration) {
        return emit_declaration(ctx, index);
    }
    switch (plan.role) {
    case node_role::unreachable:
    case node_role::operator_name:
        return -1;
    case node_role::binding_list:
        return -1;
    case node_role::binding_spec: {
        auto const initializer =
            !tree.is_leaf(index) &&
                    tree.branch(index).tag == reader::datum_branch::list &&
                    std::get<typename Ctx::source_branch>(node)
                            .children.size() >= 2
                ? foundation::result<int>{std::get<typename Ctx::source_branch>(
                                              node)
                                              .children[1]}
                : add_leaf_checked(ctx, core::core_leaf{core::core_nil{}});
        return foundation::fmap(
            [&](int emitted) {
                ctx.initializers.push_back({index, emitted});
                return -1;
            },
            initializer);
    }
    case node_role::lambda_list:
        return -1;
    case node_role::parameter_spec:
        if (!tree.is_leaf(index) &&
            tree.branch(index).tag == reader::datum_branch::list &&
            std::get<typename Ctx::source_branch>(node).children.size() >= 2) {
            ctx.initializers.push_back(
                {index,
                 std::get<typename Ctx::source_branch>(node).children[1]});
        }
        return -1;
    case node_role::function_name:
        if (tree.is_leaf(index)) {
            auto const id = name_at(ctx, index);
            if (id.valid()) {
                return add_leaf_checked(
                    ctx, core::core_leaf{core::core_function{id}});
            }
        } else if (tree.branch(index).tag == reader::datum_branch::list &&
                   ctx.plans[index].form == form_kind::lambda) {
            return emit_evaluated(ctx, tree, index, node, ctx.plans[index]);
        }
        return foundation::parse_error{
            {}, "function requires a name or lambda expression"};
    case node_role::evaluate:
        return emit_evaluated(ctx, tree, index, node, ctx.plans[index]);
    case node_role::quote_datum:
        return emit_quoted(ctx, node);
    }
    return -1;
}

// 722bb8d3-66bf-4d01-938e-1c59b5677719
/// Inherited declaration scope over core edges; the node map preserves indices.
/// A lambda's initializer children see only bindings already established.
template <class Tree, class SymbolTable>
constexpr auto classify_references(Tree &tree, SymbolTable const &symbols,
                                   int first) -> void {
    using scope = std::array<bool, SymbolTable{}.capacity()>;
    scope globals{};
    std::ranges::transform(
        std::views::iota(0, symbols.size()), globals.begin(),
        [&](int i) { return symbols.is_special(symbol::symbol_id{i}); });
    auto const scopes = foundation::scan_down<scope>(
        tree, [&](Tree const &within, int index, scope const *parent) {
            scope names = parent ? *parent : globals;
            auto const link = within.link(index);
            if (link.parent < 0 || within.is_leaf(link.parent)) {
                return names;
            }
            auto const &branch = within.branch(link.parent);
            auto const *lambda = std::get_if<core::core_lambda>(&branch.tag);
            if (!lambda) {
                return names;
            }
            bool const body = link.ordinal == branch.children.size() - 1;
            auto const current =
                std::ranges::find(lambda->bindings, link.ordinal,
                                  &core::lambda_parameter::initializer);
            int const prior =
                body ? lambda->bindings.size()
                     : static_cast<int>(current - lambda->bindings.begin());
            auto const bind = [&](scope result, symbol::symbol_id name) {
                if (name.valid()) {
                    result[name.index()] =
                        std::ranges::contains(lambda->specials, name);
                }
                return result;
            };
            names = std::ranges::fold_left(lambda->params, names, bind);
            if (body || prior >= lambda->optional_count) {
                names = bind(names, lambda->rest);
            }
            names = std::ranges::fold_left(
                lambda->bindings | std::views::take(prior), names,
                [&](scope result, core::lambda_parameter const &p) {
                    return bind(bind(result, p.name), p.supplied);
                });
            if (body) {
                names = std::ranges::fold_left(
                    lambda->declarations, names,
                    [](scope result, symbol::symbol_id name) {
                        result[name.index()] = true;
                        return result;
                    });
            }
            return names;
        });
    auto nodes =
        std::views::zip(tree.nodes(), scopes) | std::views::enumerate |
        std::views::transform(
            [first](auto const &entry) -> typename Tree::node_type {
                auto const &[index, pair] = entry;
                auto const &[original, names] = pair;
                auto node = original;
                if (index < first) {
                    return node;
                }
                if (auto *leaf = std::get_if<core::core_leaf>(&node)) {
                    if (auto *variable =
                            std::get_if<core::core_variable>(leaf)) {
                        variable->special = names[variable->id.index()];
                    }
                } else {
                    if (auto *assignment = std::get_if<core::core_assign>(
                            &std::get<typename Tree::branch_type>(node).tag)) {
                        assignment->special = names[assignment->name.index()];
                    }
                }
                return node;
            });
    tree = Tree::from_nodes(nodes, tree.root());
}
// 722bb8d3-66bf-4d01-938e-1c59b5677719 end

} // namespace detail

/// Elaborates one datum @p form into @p out, which may already hold earlier
/// forms, and returns the index of the node that is this form's root.
///
/// The root is *returned* rather than set, because a program is a sequence
/// of top-level forms sharing one arena: whoever reads them decides what
/// joins them, and a closure made by an earlier form must still be able to
/// name a node an equally long-lived tree owns. @ref elaborate is this with
/// one form and the root set.
///
/// @tparam MaxNodes    Core-tree node capacity (deduced from @p out).
/// @tparam MaxChildren Maximum subexpressions per core node (deduced).
/// @tparam DatumNodes  The form's node capacity (deduced).
/// @tparam DatumList   The form's per-list capacity (deduced).
/// @tparam SymbolTable The symbol table instantiation; needs @c find,
///                     @c intern, and the capacity observers of
///                     @c symbol::symbol_table.
/// @param  form    The datum to lower; must have a root.
/// @param  symbols The table @p form's names were interned into.
/// @param  out     The arena to emit into.
/// @return The emitted form's root index in @p out, or the leftmost failure.
// 53eabd7c-d0c2-4f0e-a63b-3260a0151044
template <int MaxNodes, int MaxChildren, int DatumNodes, int DatumList,
          class SymbolTable>
[[nodiscard]] constexpr auto
elaborate_into(reader::datum_tree<DatumNodes, DatumList> const &form,
               SymbolTable &symbols,
               core::core_tree<MaxNodes, MaxChildren> &out)
    -> foundation::result<int> {
    static_assert(MaxChildren >= 3,
                  "a core node must hold an if's three arms and a pair's two "
                  "halves");
    using context = detail::emit_context<MaxNodes, MaxChildren, DatumNodes,
                                         DatumList, SymbolTable>;
    return foundation::and_then(
        detail::lower_atoms(form, symbols),
        [&symbols,
         &out](detail::lowered_tree<DatumNodes, DatumList> const &lowered)
            -> foundation::result<int> {
            if (lowered.root() < 0) {
                return foundation::parse_error{{}, "form has no root"};
            }
            auto const plans =
                detail::plan_nodes(lowered, detail::resolve_operators(symbols));
            context ctx{lowered, plans, symbols, out};
            auto const named = detail::name_tagbodies(ctx);
            if (!named.has_value()) {
                return named.error();
            }
            // The paramorphism: bottom-up over the source, each node's
            // carrier its emitted core index, each layer arriving with
            // its child slots already emitted. Its return value is the
            // root's index, which is the one fact the caller needs.
            // para_short's value is the root's carrier: the emitted
            // form's root index, which is the one fact the caller needs.
            int const first = out.size();
            auto const emitted = foundation::para_short<int>(
                lowered,
                [&ctx](typename context::source_tree const &tree, int index,
                       typename context::layer const &layer) {
                    return detail::emit_node(ctx, tree, index, layer);
                });
            return foundation::fmap(
                [&](int root) {
                    detail::classify_references(out, symbols, first);
                    return root;
                },
                emitted);
        });
}

/// Elaborates one datum @p form into the core tree it means, interning into
/// @p symbols the quote-family operators that quoted data needs and the
/// reader never spelled.
///
/// Recognizes `quote` (spelled either way), `if`, `progn`, `defun`, `block`,
/// `return-from`, `unwind-protect`, `catch`, `throw`, `tagbody`, `go` and the
/// lambda, binding and definition operators; every other compound form in an
/// expression position is a call, with the callee resolved in the function
/// namespace (Lisp-2). Self-evaluating atoms are integers, characters,
/// strings, keywords, `NIL`, `T` and vectors; a ratio or float literal is
/// readable but not yet executable (decision D19), and neither is the
/// backquote family.
///
/// @tparam MaxNodes    Core-tree node capacity.
/// @tparam MaxChildren Maximum subexpressions per core node.
/// @tparam DatumNodes  The form's node capacity (deduced).
/// @tparam DatumList   The form's per-list capacity (deduced).
/// @tparam SymbolTable The symbol table instantiation.
/// @param  form    The datum to lower; must have a root.
/// @param  symbols The table @p form's names were interned into.
/// @return The core tree, or the leftmost failure.
template <int MaxNodes = default_max_nodes,
          int MaxChildren = default_max_children, int DatumNodes, int DatumList,
          class SymbolTable>
[[nodiscard]] constexpr auto
elaborate(reader::datum_tree<DatumNodes, DatumList> const &form,
          SymbolTable &symbols)
    -> foundation::result<core::core_tree<MaxNodes, MaxChildren>> {
    using out_tree = core::core_tree<MaxNodes, MaxChildren>;
    out_tree out;
    return foundation::and_then(
        elaborate_into(form, symbols, out),
        [&out](int root) -> foundation::result<out_tree> {
            out.set_root(root);
            return out;
        });
}
// 53eabd7c-d0c2-4f0e-a63b-3260a0151044 end

} // namespace smd::cl::elaborator

#endif
