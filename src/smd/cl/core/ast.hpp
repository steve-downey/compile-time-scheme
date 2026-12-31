// src/smd/cl/core/ast.hpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_CORE_AST_HPP
#define SRC_SMD_CL_CORE_AST_HPP

#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree.hpp>
#include <smd/cl/foundation/tagged_tree_instances.hpp>
#include <smd/cl/symbol/symbol_id.hpp>

#include <array>
#include <cstddef>
#include <string_view>
#include <variant>

namespace smd::cl::core {

/// Maximum length, in characters, of a string literal the core can carry.
///
/// Deliberately not shared with the reader's @c reader::max_string_chars:
/// the core does not depend on the reader, and the elaborator diagnoses a
/// literal that does not fit rather than truncating it, so the two may
/// differ without anything being silently lost.
inline constexpr int max_string_chars = 128;

/// Maximum number of parameters a @ref core_lambda can name.
///
/// A constant rather than a template parameter, for the same reason
/// @ref max_string_chars is one: a lambda's parameter list is storage
/// inside a node, and decision D14 keeps capacities out of type identity.
inline constexpr int max_lambda_params = 64;

/// A fixnum literal in the elaborated core.
struct core_fixnum {
    int value = 0; ///< The literal value.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_fixnum, core_fixnum)
        -> bool = default;
};

// 01c40466-6b6c-4651-b7b6-98c7a289ef5d
/// A VARIABLE-namespace reference: a symbol used as an expression,
/// resolved among variable bindings, never among function bindings
/// (Lisp-2). Carries the interned @ref symbol::symbol_id (decision D12),
/// so a compiled program never holds a view into reader storage — the
/// dangling-name failure the old tree's @c core_symbol documents cannot
/// arise.
struct core_variable {
    symbol::symbol_id id{}; ///< The referenced symbol.
    bool special = false;   ///< Bypass lexical locations for this reference.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_variable, core_variable)
        -> bool = default;
};

/// A FUNCTION-namespace lookup producing a first-class function object.
struct core_function {
    symbol::symbol_id id{}; ///< The function name, never a variable lookup.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_function, core_function)
        -> bool = default;
};

/// A self-evaluating keyword literal.
struct core_keyword {
    symbol::symbol_id id{}; ///< The interned keyword.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_keyword, core_keyword)
        -> bool = default;
};

/// The self-evaluating `nil` constant: the sole false value and the empty
/// list. Distinct from @ref core_variable so a bare `NIL` elaborates to a
/// constant, not a variable lookup.
struct core_nil {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_nil, core_nil) -> bool = default;
};

/// The canonical `t` (true) constant, distinct from @ref core_variable
/// for the same reason as @ref core_nil.
struct core_t {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_t, core_t) -> bool = default;
};

/// A self-evaluating character literal.
struct core_character {
    char value = 0; ///< The character.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_character, core_character)
        -> bool = default;
};

/// A self-evaluating string literal, carrying its own characters.
///
/// The storage is the core's, not the reader's: a compiled program holds no
/// view into the datum arena, for the same reason @ref core_variable holds a
/// @ref symbol::symbol_id rather than a name (decision D12). The fixed
/// capacity is storage, not type identity, so decision D14 is untouched —
/// @ref max_string_chars is a constant, never a template parameter.
struct core_string {
    std::array<char, max_string_chars> storage{}; ///< The characters.
    int length = 0; ///< Number of valid characters in storage.

    /// Returns the contents as a view into this object's own storage,
    /// valid while this @c core_string (or the copy it was taken from) is
    /// alive.
    [[nodiscard]] constexpr auto view() const -> std::string_view {
        return std::string_view(storage.data(),
                                static_cast<std::size_t>(length));
    }

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_string const &, core_string const &)
        -> bool = default;
};

/// A number literal a fixnum cannot hold, an integer outside the fixnum
/// range, a ratio or a float, carrying its spelling.
///
/// The core holds the digits as the source spelled them, in their radix,
/// and the machine reads them into a bignum, a ratio or a float when it
/// evaluates the literal, so the core needs no number type of its own. The
/// storage is fixed for the reason @ref core_string's is, and the length,
/// the radix and the float flag fit in the space of its `int` length, so
/// this leaf is no larger than a string's.
struct core_number {
    std::array<char, max_string_chars> storage{}; ///< The spelling.
    short length = 0;         ///< Number of valid characters in storage.
    unsigned char radix = 10; ///< The radix the digits are spelled in.
    bool floating = false;    ///< Float syntax, always in decimal.

    /// Returns the spelling, sign included, as a view into this object's
    /// own storage.
    [[nodiscard]] constexpr auto view() const -> std::string_view {
        return std::string_view(storage.data(),
                                static_cast<std::size_t>(length));
    }

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_number const &, core_number const &)
        -> bool = default;
};

/// A symbol used as *data* rather than as a variable reference: what
/// `'foo` denotes. Distinct from @ref core_variable because the position
/// decides the namespace, not the atom — the same interned
/// @ref symbol::symbol_id reaches the evaluator as a value here and as a
/// lookup there.
struct core_quoted_symbol {
    symbol::symbol_id id{}; ///< The symbol, as a value.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_quoted_symbol, core_quoted_symbol)
        -> bool = default;
};

/// A core-tree leaf: one expression that has no subexpressions.
using core_leaf = std::variant<core_fixnum, core_variable, core_keyword,
                               core_nil, core_t, core_character, core_string,
                               core_quoted_symbol, core_function, core_number>;
// 01c40466-6b6c-4651-b7b6-98c7a289ef5d end

// 60da8def-db67-496e-9b36-6c544c60bc1e
/// A FUNCTION-namespace call (Lisp-2): the callee is a symbol resolved in
/// the function namespace, not a subexpression, so it lives in the tag;
/// the children are the argument expressions, left to right.
struct core_call {
    symbol::symbol_id callee{}; ///< The called function's symbol.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_call, core_call) -> bool = default;
};

/// An indirect call: one callable child and its argument expressions.
/// The callable is first by default; lowered bindings may put it last.
/// A named core_call cannot express evaluating its callee as a subform.
///
/// MULTIPLE-VALUE-CALL is this call with every value of each argument form
/// passed as arguments, so it needs a flag rather than a tag (decision D18).
struct core_invoke {
    /// Lowered parallel bindings evaluate init forms before the callable.
    bool callee_last = false;
    /// Each argument form contributes all its values, not only the first.
    bool spread_values = false;
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_invoke, core_invoke)
        -> bool = default;
};

/// Stores its one child's value in the nearest lexical or global binding.
/// Assignment cannot be expressed by the existing pure core operations.
struct core_assign {
    symbol::symbol_id name{};
    bool special = false;

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_assign, core_assign)
        -> bool = default;
};

/// Proclaims a special and optionally initializes its global value slot.
/// Conditional initialization must skip its child when a value already exists.
struct core_defvar {
    symbol::symbol_id name{};
    bool always = false;
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_defvar, core_defvar)
        -> bool = default;
};

/// A two- or three-armed conditional; children are test, then, and
/// (optionally) else.
struct core_if {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_if, core_if) -> bool = default;
};

/// A sequence evaluated left to right for the last child's value;
/// children are the body forms.
struct core_progn {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_progn, core_progn) -> bool = default;
};

/// Hermetic pair construction, used only to build quoted list data;
/// children are the car and the cdr.
///
/// Decision D18 says lower onto existing forms before adding a tag, and the
/// existing form here would be @ref core_call to `cons` — which is wrong,
/// not merely inelegant. ANSI quoted data is a literal, not a call, so
/// `'(1 2)` must not depend on what the function slot of `CONS` holds; a
/// program that redefines `cons` still gets pairs from its quoted lists.
/// That is a semantics no existing tag expresses, which is exactly D18's
/// stated exception.
struct core_cons {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_cons, core_cons) -> bool = default;
};

/// Hermetic vector construction, for a vector literal; children are the
/// elements, already quoted.
///
/// This is @ref core_cons's exception again: `#(1 2)` is a literal, so it
/// must not depend on what the function slot of `VECTOR` holds.
struct core_vector {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_vector, core_vector)
        -> bool = default;
};

// 60da8def-db67-496e-9b36-6c544c60bc1e end

// 7d0ac0a1-9c4e-4f2b-8a2e-3f4b6d1e5c07
// 4e0247ba-930a-4f0c-9be3-4a3b67cb99b5
// 626808de-25c7-42e6-a568-55875b5f7aa5
/// Binding phases following required parameters in an ordinary lambda list.
enum class parameter_kind { optional, keyword, auxiliary };

/// Initializer names a lambda child, or -1 for NIL.
struct lambda_parameter {
    symbol::symbol_id name{};
    symbol::symbol_id supplied{};
    int initializer = -1;
    parameter_kind kind = parameter_kind::optional;
    symbol::symbol_id keyword{}; ///< External name, for keyword parameters.

    // HIDDEN FRIEND
    friend constexpr auto operator==(lambda_parameter const &,
                                     lambda_parameter const &)
        -> bool = default;
};

/// A function definition: explicit parameter initializers are children,
/// followed by the body. Initializer indices are child ordinals, so every
/// expression remains visible to tree traversals and owned by the core.
///
/// Evaluating this node allocates a closure over the current lexical
/// environment; core_defun installs the same representation in a function slot.
struct core_lambda {
    foundation::static_vector<symbol::symbol_id, max_lambda_params>
        params{}; ///< Required parameter names, left to right.
    foundation::static_vector<lambda_parameter, max_lambda_params>
        bindings{}; ///< Optional, keyword and aux parameters, in binding order.
    int optional_count = 0;
    bool has_key = false;
    bool allow_other_keys = false;
    symbol::symbol_id rest{}; ///< Invalid when there is no rest parameter.
    foundation::static_vector<symbol::symbol_id, max_lambda_params * 2>
        specials{}; ///< Binding names classified when this code is elaborated.
    foundation::static_vector<symbol::symbol_id, max_lambda_params * 2>
        declarations{}; ///< Body-local SPECIAL declarations, including free
                        ///< names.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_lambda const &, core_lambda const &)
        -> bool = default;
};
// 626808de-25c7-42e6-a568-55875b5f7aa5 end
// 4e0247ba-930a-4f0c-9be3-4a3b67cb99b5 end

/// Installs its one child — a @ref core_lambda — in a symbol's function
/// slot, and evaluates to that symbol.
///
/// This is the node that closes DIV-0009. The recursion works because the
/// name is resolved in the function slot at *call* time rather than
/// captured at definition time, so a body that calls its own name finds the
/// definition that is being installed. Decision D18 asks for a lowering
/// before a tag: there is none to be had, because "put this function in
/// that symbol's function slot" is not something any other core form says.
struct core_defun {
    symbol::symbol_id name{}; ///< The symbol whose function slot to set.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_defun, core_defun) -> bool = default;
};

/// A named exit point; children are the body forms, evaluated for the last
/// one's value.
///
/// A block is where the question "is this unwind aimed at me?" is asked,
/// and it is asked against this node's own name (decision D13).
struct core_block {
    symbol::symbol_id name{}; ///< The block's name.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_block, core_block) -> bool = default;
};

/// Puts an unwind in flight toward the named block, carrying its one
/// child's value, or `nil` if it has no child.
struct core_return_from {
    symbol::symbol_id name{}; ///< The block to return from.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_return_from, core_return_from)
        -> bool = default;
};

/// Evaluates its first child, then its remaining children as cleanup —
/// whichever way the first child completed.
///
/// The one form whose meaning is stated in terms of all three channels at
/// once, which is why it arrives in the phase that split them.
struct core_unwind_protect {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_unwind_protect, core_unwind_protect)
        -> bool = default;
};

/// Establishes a dynamic exit point; children are the tag form and the body.
///
/// A @ref core_block cannot express it: the tag is a value computed on entry,
/// and a throw finds the exit point among the active continuations rather
/// than in the lexical scope.
struct core_catch {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_catch, core_catch) -> bool = default;
};

/// Exits to the innermost active catch whose tag is EQ to the first child's
/// value, carrying the second child's value.
struct core_throw {
    // HIDDEN FRIEND
    friend constexpr auto operator==(core_throw, core_throw) -> bool = default;
};

/// A sequence of statements that an exit can re-enter; children are the
/// statements, and the form's value is `nil`.
///
/// The exit is a @ref core_return_from naming this node, whose value is the
/// ordinal of the statement to continue from. `go` therefore needs no tag of
/// its own (decision D18). This node needs one because a @ref core_block ends
/// when it catches an exit and a tagbody continues.
struct core_tagbody {
    symbol::symbol_id name{}; ///< Uninterned, so no source name collides.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_tagbody, core_tagbody)
        -> bool = default;
};

/// A core-tree branch tag: what a compound expression is. The elaborator
/// grows this variant as it lowers more special operators; decision D18
/// keeps that growth slow — prefer lowering onto existing forms over new
/// tags.
using core_tag =
    std::variant<core_call, core_invoke, core_assign, core_defvar, core_if,
                 core_progn, core_cons, core_lambda, core_defun, core_block,
                 core_return_from, core_unwind_protect, core_catch, core_throw,
                 core_tagbody, core_vector>;
// 7d0ac0a1-9c4e-4f2b-8a2e-3f4b6d1e5c07 end

/// The elaborated core tree: a self-contained @ref foundation::tagged_tree
/// value whose leaves are @ref core_leaf and whose branches are
/// @ref core_tag, carrying the Foldable and Traversable instances of
/// <smd/cl/foundation/tagged_tree_instances.hpp> from the start
/// (decision D15) rather than retrofitted. Builders add children before
/// parents, left to right, so those instances' documented leaf order is
/// left-to-right source order.
///
/// @tparam MaxNodes    Maximum tree nodes.
/// @tparam MaxChildren Maximum subexpressions per node.
template <int MaxNodes, int MaxChildren>
using core_tree =
    foundation::tagged_tree<core_leaf, core_tag, MaxNodes, MaxChildren>;

} // namespace smd::cl::core

#endif
