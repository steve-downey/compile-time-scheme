// src/smd/cl/eval/machine.hpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_MACHINE_HPP
#define SRC_SMD_CL_EVAL_MACHINE_HPP

#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/condition.hpp>
#include <smd/cl/eval/environment.hpp>
#include <smd/cl/eval/floating.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/print.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/kit/foundation/segmented_vector.hpp>

#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace smd::cl::eval {

/// Everything one machine is allowed to consume.
///
/// A single structural aggregate rather than six template parameters, so
/// that an instantiation reads as a configuration and not as an argument
/// list. Every field is storage or budget; none of them reaches a value
/// (decision D14).
struct limits {
    int cells = 1024;       ///< Cons cells, environments included.
    int string_chars = 512; ///< Characters across all string objects.
    int closures = 32;      ///< Closures.
    int digits = 128;       ///< Digits across all bignums, 32 bits each.
    int ratios = 32;        ///< Distinct ratios.
    int frames = 256;       ///< Continuation frames: the recursion depth.
    int call_args = 64;     ///< Arguments to any one call.
    int steps = 200000;     ///< Machine steps before the budget is spent.
    /// Whether storage grows as a program needs it. If it does, the cells,
    /// characters, closures, digits, ratios and frames above bound nothing,
    /// and a machine is not usable as a constant.
    bool grows = false;

    // HIDDEN FRIEND
    friend constexpr auto operator==(limits, limits) -> bool = default;
};

/// Returns @p bounded with storage that grows and with no budget of steps
/// to speak of, which is what a program that runs later than it was
/// compiled is given.
[[nodiscard]] constexpr auto growing(limits bounded) -> limits;

/// The heap a machine with @p Limits keeps its objects in.
template <limits Limits>
using heap_for =
    std::conditional_t<Limits.grows, growing_heap,
                       heap<Limits.cells, Limits.string_chars, Limits.closures,
                            Limits.digits, Limits.ratios>>;

constexpr auto growing(limits bounded) -> limits {
    bounded.grows = true;
    bounded.steps = std::numeric_limits<int>::max();
    return bounded;
}

namespace detail {

/// Lexical variables and block names occupy separate namespaces.
struct lexical_scope {
    value variables{};
    value blocks{};
};

/// Waiting for a test, to choose an arm of `if`.
struct k_if {
    int node = -1;               ///< The `core_if` node.
    detail::lexical_scope env{}; ///< The environment its arms are evaluated in.
};

/// Waiting for one body form, to evaluate the next; the value of the last
/// one is the value of the sequence.
struct k_sequence {
    int node = -1;               ///< The node whose children are the body.
    detail::lexical_scope env{}; ///< The environment the body is evaluated in.
    int next = 0;                ///< Index of the child to evaluate next.
};

/// Waiting for one subform, to evaluate the next and then combine them —
/// the arguments of a call, or the two halves of a hermetic pair. Each
/// subform contributes its primary value, except where
/// @ref takes_all_values says it contributes every value.
///
/// @tparam MaxArgs Maximum subforms this frame can collect.
template <int MaxArgs>
struct k_arguments {
    int node = -1; ///< The node being combined.
    detail::lexical_scope
        env{};    ///< The environment its subforms are evaluated in.
    int next = 0; ///< Index of the subform to evaluate next.
    foundation::static_vector<value, MaxArgs>
        collected{}; ///< Subform values so far, left to right.
};

// d790cbf4-a399-4c5f-97fd-11f8ca7d7cdf
/// Returns true if the subform at @p index of a form tagged @p tag
/// contributes all of its values rather than only its primary value: the
/// result form of THROW, and every form after the function in
/// MULTIPLE-VALUE-CALL. Every other frame that waits for a subform takes its
/// primary value; a frame that does not wait for one passes on whatever
/// completes the form, all its values included.
[[nodiscard]] constexpr auto takes_all_values(core::core_tag const &tag,
                                              int index) -> bool {
    if (std::holds_alternative<core::core_throw>(tag)) {
        return index == 1;
    }
    auto const *invoke = std::get_if<core::core_invoke>(&tag);
    return invoke != nullptr && invoke->spread_values && index >= 1;
}
// d790cbf4-a399-4c5f-97fd-11f8ca7d7cdf end

/// Waiting for a parameter initializer, or an already-supplied argument.
/// Keeping binding in a frame lets defaults call Lisp functions or unwind.
template <int MaxArgs>
struct k_parameters {
    int node = -1;
    lexical_scope env{};
    foundation::static_vector<value, MaxArgs> args{};
    int next = 0;
    bool tail_bound = false;
};

/// Waiting for an assignment's value, with the lexical scope to update.
struct k_assign {
    symbol::symbol_id name{};
    bool special = false;
    lexical_scope env{};
};

/// A dynamic binding restores both the old value and its unbound state.
struct k_dynamic {
    symbol::symbol_id name{};
    std::optional<value> previous{};
};
struct k_defvar {
    symbol::symbol_id name{};
};

/// Waiting for a block's body, ready to catch an unwind aimed at this name.
struct k_block {
    symbol::symbol_id name{}; ///< The name this exit point answers to.
    int activation = -1;      ///< This invocation of the block.
};

/// Waiting for a `return-from` result, to put it in flight.
struct k_return_from {
    symbol::symbol_id name{}; ///< The block being returned from.
    int activation = -1; ///< Captured lexical activation, not dynamic lookup.
};

// 4ff98c9e-119d-429d-8299-74892ae959df
/// Waiting for a `catch` tag's value; the exit point is not active yet.
struct k_catch_tag {
    int node = -1;               ///< The `core_catch` node.
    detail::lexical_scope env{}; ///< The environment its body runs in.
};

/// Waiting for a catch's body, ready to catch a throw that selected it.
struct k_catch {
    value tag{};         ///< What a throw compares with EQ.
    int activation = -1; ///< This invocation of the catch.
};

/// Waiting for a statement, to run the next one or the one an exit names.
/// The frame stays on the stack while control transfers within the tagbody,
/// so a loop built from `go` runs in constant control depth.
struct k_tagbody {
    int node = -1;               ///< The `core_tagbody` node.
    detail::lexical_scope env{}; ///< The environment its statements run in.
    int next = 0;                ///< Index of the statement to run next.
    int activation = -1;         ///< This invocation of the tagbody.
};
// 4ff98c9e-119d-429d-8299-74892ae959df end

// 2e6f8b3a-51d7-4a0c-9f6e-7c2b1d0a4e58
/// Waiting for a protected form, then for each cleanup in turn.
///
/// This frame is where `unwind-protect`'s run-the-cleanup-on-every-exit-path
/// property is *reconstructed*, which
/// `docs/compiler_architecture.org` names as the consequence of splitting
/// the channels that has to be planned for rather than discovered. Under a
/// one-wire result, the four outcomes are merged before `unwind-protect`
/// sees them, so a single unconditional statement suffices. Here they are
/// not merged, so the frame saves whichever of the three arrived, runs the
/// cleanups, and re-emits the saved one. Cleanup on all three channels is
/// then a property of the frame's shape rather than a checklist item.
struct k_protect {
    int node = -1;               ///< The `core_unwind_protect` node.
    detail::lexical_scope env{}; ///< The environment its children run in.
    int stage = 0; ///< Which child is running: 0 protected, 1+ cleanup.
    outcome saved{value{}}; ///< How the protected form completed.
};
// 2e6f8b3a-51d7-4a0c-9f6e-7c2b1d0a4e58 end

// c0b1f326-cf8c-4f5a-a5fe-ce852045996b
/// The extent of one handler cluster: HANDLER-BIND's body runs above this
/// frame, and the cluster is visible to a signal while it is on the stack.
///
/// The clusters form a chain through @c outer, and the machine's
/// @c handlers_ register names the innermost visible one. That is a dynamic
/// binding of the handler chain, restored when this frame is left by any of
/// the three channels, which is how SBCL binds its own list of clusters.
struct k_handlers {
    value cluster{}; ///< `(type handler type handler ...)`, types as symbols.
    int outer = -1;  ///< The cluster visible before this one, or none.
};

/// Which operator began a signal, and so what happens when no handler
/// takes it.
enum class signal_kind : unsigned char {
    signal, ///< SIGNAL: returns `nil`.
    warn,   ///< WARN: returns `nil`.
    error   ///< ERROR, or an error the machine found: leaves as an error.
};

/// A signal in progress, which tries one handler per machine step.
///
/// Nothing unwinds while it searches. A handler runs above this frame, at
/// the point of signaling, with the handler chain set to the clusters
/// outside its own; when it returns it has declined, and the search goes
/// on. A handler that transfers control leaves through this frame, which
/// restores the chain.
struct k_signal {
    value condition{};        ///< What was signaled.
    signal_kind kind{};       ///< What happens when no handler takes it.
    char const *message = ""; ///< The error a declined ERROR leaves with.
    int cluster = -1;         ///< The cluster being searched, or none left.
    value rest{};             ///< Its handlers not yet tried.
    int saved = -1;           ///< The handler chain when the signal began.
};
// c0b1f326-cf8c-4f5a-a5fe-ce852045996b end

// cbb73754-a56b-4e20-941d-dbba1510e674
/// The extent of one restart cluster: the restarts are visible while this
/// frame is on the stack.
///
/// Nothing hides a restart the way a running handler hides its own cluster,
/// so the visible restarts are exactly the clusters on the stack, innermost
/// first, and they need no register of their own. A restart the machine
/// establishes itself, such as WARN's MUFFLE-WARNING, is an exit to this
/// frame, which makes the operator that established it return `nil`.
struct k_restarts {
    value cluster{};     ///< Its restarts, in the order they were made.
    int activation = -1; ///< The exit point its own restarts name, or none.
};
// cbb73754-a56b-4e20-941d-dbba1510e674 end

// 6cd3e3bf-e634-40d2-9abf-d774e9da0719
/// One pair of objects EQUAL or EQUALP has still to compare.
///
/// EQUAL descends conses, and a descent is a stack. This frame is that
/// stack's entry, so the depth of a comparison is the machine's diagnosed
/// frame capacity rather than C++ recursion. A cdr chain reuses its frame;
/// only a car that is itself a cons pushes another. EQUALP also descends
/// strings and vectors, by walking lists of their elements in the frame.
struct k_equal {
    value left{};         ///< What remains of the first object.
    value right{};        ///< What remains of the second.
    bool lenient = false; ///< EQUALP rather than EQUAL.
};
// 6cd3e3bf-e634-40d2-9abf-d774e9da0719 end

// 5acd5a4f-00b4-4dc8-aaad-487611696802
/// What a list walk is waiting for from the call it made.
enum class walk_stage : unsigned char {
    advance, ///< Nothing: go on to the next element.
    key,     ///< The key of the current element.
    test,    ///< Whether the current element satisfies the test.
    call,    ///< What the function made of the current element.
    empty    ///< REDUCE's function called with no arguments.
};

/// A list operation that calls a function of the program's, in progress.
///
/// MAPCAR, REDUCE, FIND and their relatives share this one frame. It
/// visits one element at a time: it makes the call the element needs, the
/// key and then the test, or the function, and waits for the answer above
/// itself on the stack, as a signal waits for each handler. So the function
/// can signal, invoke a restart or exit nonlocally, and a long list costs
/// machine steps and not C++ stack.
struct k_walk {
    builtin_op op{};       ///< Which operation.
    walk_stage stage{};    ///< What the pending call answers.
    bool negate = false;   ///< `:test-not`, or REMOVE-IF-NOT.
    bool backward = false; ///< Visiting a reversed copy, for `:from-end`.
    bool seeded = false;   ///< REDUCE: @c result holds a value.
    bool spells = false;   ///< REMOVE of a string, or MAP to a string type:
                           ///< a string of what it gathers.
    bool vectors = false;  ///< REMOVE of a vector, or MAP to a vector type:
                           ///< a vector of what it gathers.
    value function{};      ///< The test, predicate, or function applied.
    value key{};           ///< The key function, or `nil` for none.
    value item{};          ///< The item sought; MAPC, MAPL and MAP-INTO's
                           ///< answer.
    value rest{};          ///< The tail not yet visited; MAP: the cursors.
    value current{};       ///< The tail whose car is being visited;
                           ///< MAP-INTO: the cell the next answer goes in.
    value element{};       ///< The element being visited.
    value result{};        ///< What has been gathered so far.
    cons_ref last{};       ///< The last cell of a gathered list.
    int index = 0;         ///< The position of the next element.
    int position = 0;      ///< The position of the element being visited.
    int start = 0;         ///< The first position tested.
    int end = 0;           ///< One past the last position tested.
    int remaining = -1;    ///< REMOVE: matches still to drop; -1 for all.
                           ///< MAP-INTO: places still to store.
};
// 5acd5a4f-00b4-4dc8-aaad-487611696802 end

// 3ec7e868-aefd-4d8b-a3b1-e6db8c143382
/// What a sort is waiting for from the call it made.
enum class sort_stage : unsigned char {
    right_key, ///< The key of the right run's first element.
    left_key,  ///< The key of the left run's first element.
    test       ///< Whether the right element goes before the left.
};

/// SORT or STABLE-SORT of a list, in progress: a bottom-up merge sort.
///
/// Each pass merges neighbouring runs of @c width cells into runs twice as
/// long, and the passes stop when one run holds the whole list. A merge
/// compares the first elements of its two runs by calling the predicate,
/// one call per machine state, and moves the winning cell onto the end of
/// the pass's output. The cells moved are the argument's own, so a sort
/// makes no cell and needs no storage beyond this frame. A tie keeps the
/// left element first, which is what makes the sort stable.
///
/// A string or a vector is sorted as a fresh list of its elements, which
/// are then stored back into it, so it keeps its identity, and the
/// predicate sees the sequence whole for as long as the sort runs.
struct k_sort {
    sort_stage stage{}; ///< What the pending call answers.
    value predicate{};  ///< The ordering predicate.
    value key{};        ///< The key function, or `nil` for none.
    value pending{};    ///< The cells this pass has not reached.
    value merged{};     ///< The first cell this pass has output.
    cons_ref last{};    ///< The last cell this pass has output.
    value left{};       ///< The left run of the merge in progress.
    value right{};      ///< The right run of the merge in progress.
    value right_key{};  ///< The key of the right run's first element.
    value target{};     ///< The string or vector sorted, or `nil`.
    int width = 1;      ///< The length of the runs this pass merges.
    int length = 0;     ///< The length of the whole list.
};

/// What a set operation is waiting for from the call it made.
enum class set_stage : unsigned char {
    key,   ///< The key of the element of the first list.
    member ///< Whether that key is in the second list.
};

/// UNION, INTERSECTION, SET-DIFFERENCE, SUBSETP or ADJOIN, in progress.
///
/// Each element of the first list is looked for in the second by a MEMBER
/// walk this frame pushes above itself, with the element's key as the item
/// and the operation's test and key. ADJOIN is the case of a first list of
/// one element.
struct k_set {
    builtin_op op{};     ///< Which operation.
    set_stage stage{};   ///< What the pending call answers.
    bool negate = false; ///< `:test-not`.
    value test{};        ///< The test.
    value key{};         ///< The key function, or `nil` for none.
    value rest{};        ///< The elements of the first list not visited.
    value other{};       ///< The second list.
    value element{};     ///< The element being looked for.
    value result{};      ///< What has been gathered so far.
    cons_ref last{};     ///< The last cell of a gathered list.
};

/// What SUBST is waiting for from the call it made.
enum class subst_stage : unsigned char {
    key, ///< The key of the subtree being looked at.
    test ///< Whether the subtree matches.
};

/// SUBST, in progress: a copy of the tree with the matching subtrees
/// replaced.
///
/// Each cons that does not match is copied, and the copy keeps the
/// original's halves until the walk looks at them. The copies whose halves
/// are still to be looked at wait on a list, so the walk needs no stack,
/// and a subtree that matches is never looked inside.
struct k_subst {
    subst_stage stage{}; ///< What the pending call answers.
    bool negate = false; ///< `:test-not`.
    bool in_cdr = false; ///< Whether @c subtree is @c cell's cdr.
    value replacement{}; ///< What a matching subtree becomes.
    value item{};        ///< What a subtree is tested against.
    value test{};        ///< The test.
    value key{};         ///< The key function, or `nil` for none.
    value result{};      ///< The copy of the whole tree.
    value pending{};     ///< Copied cells whose halves are still to see.
    value subtree{};     ///< The subtree being looked at.
    cons_ref cell{};     ///< The copied cell that holds it; none for the root.
};
// 3ec7e868-aefd-4d8b-a3b1-e6db8c143382 end

// f7088afc-fae0-407d-af63-54fb4b1584bf
/// What SEARCH or MISMATCH is waiting for from the call it made.
enum class match_stage : unsigned char {
    left_key,  ///< The key of the first sequence's element.
    right_key, ///< The key of the second sequence's element.
    test       ///< Whether the two elements match.
};

/// SEARCH or MISMATCH, in progress: two sequences compared element by
/// element.
///
/// Each sequence is a fresh list of just the elements within its bounds by
/// the time the frame starts, whether it was a list or a string. MISMATCH
/// compares the two once: from the front, or for `:from-end` from the back,
/// over lists made in reverse. SEARCH compares the first with the second
/// at one offset after another, rising, or for `:from-end` falling, and
/// stops at the first offset where the whole of the first matches. Each
/// key and test call is a machine state of its own, as in a walk.
struct k_match {
    builtin_op op{};        ///< SEARCH or MISMATCH.
    match_stage stage{};    ///< What the pending call answers.
    bool negate = false;    ///< `:test-not`.
    bool from_end = false;  ///< `:from-end`.
    value test{};           ///< The test.
    value key{};            ///< The key function, or `nil` for none.
    value first{};          ///< The first sequence's bounded elements.
    value second{};         ///< The second sequence's bounded elements.
    value left{};           ///< What of the first is still to compare.
    value right{};          ///< What of the second is still to compare.
    value left_key{};       ///< The key of the left element.
    int matched = 0;        ///< How many elements have matched so far.
    int candidate = 0;      ///< SEARCH: the offset compared at.
    int last_candidate = 0; ///< SEARCH: the greatest offset there is.
    int start1 = 0;         ///< Where the first sequence's bounds start.
    int end1 = 0;           ///< Where the first sequence's bounds end.
    int start2 = 0;         ///< Where the second sequence's bounds start.
};
// f7088afc-fae0-407d-af63-54fb4b1584bf end

} // namespace detail

// 0b7a5e42-9d3c-4b19-83f4-6e5c2a1b7d04
/// A small-step abstract machine that evaluates an elaborated core tree.
///
/// **Why a machine and not a recursive walk.** The rules say a recursion
/// over a tree is a catamorphism, and R4's elaborator is three folds over
/// node indices for exactly that reason. Evaluation is not one of those
/// folds and cannot be made into one: a fold visits every node in a fixed
/// order, and evaluation visits `if`'s arms selectively, a function body
/// once per call rather than once per node, and — with `return-from` — not
/// at all past the point of an unwind. What it *is* is continuation-passing
/// style with the continuations defunctionalised: @c detail::k_if and its
/// siblings are the continuation constructors, the frame stack is the
/// continuation, and @c step is the transition function. That leaves one
/// loop, and it lives in @ref foundation::trampoline rather than here.
///
/// A consequence worth having: no evaluation recursion is C++ recursion, so
/// the depth a program may reach is a diagnosed capacity (@c limits::frames)
/// rather than the C++ stack, at compile time as at run time.
///
/// **How a step completes.** With one of the three alternatives of
/// @ref outcome, per decision D13. A frame receives one and decides: most
/// pass an error or a foreign unwind straight through, @c detail::k_block,
/// @c detail::k_catch and @c detail::k_tagbody catch an unwind aimed at their
/// own activation, and @c detail::k_protect intercepts all three.
///
/// @tparam Limits      Storage and budget.
/// @tparam CoreTree    The @ref core::core_tree instantiation to evaluate.
/// @tparam SymbolTable The symbol table; its function slot must hold a
///                     @ref function_binding.
template <limits Limits, class CoreTree, class SymbolTable>
class machine {
  public:
    /// This machine's object storage.
    using heap_type = heap_for<Limits>;

    /// Evaluates trees of @p program, resolving names in @p symbols.
    constexpr machine(CoreTree const &program, SymbolTable &symbols,
                      standard_symbols known);

    /// Evaluates the node @p root and returns how it completed.
    ///
    /// A spent step budget is the one failure the machine reports as an
    /// error of its own rather than as a program outcome.
    [[nodiscard]] constexpr auto run(int root) -> outcome;

    /// Evaluates the program's root node.
    /// @pre the program has a root
    [[nodiscard]] constexpr auto run() -> outcome;

    /// Invokes @p target on @p args from an empty control stack and returns
    /// how the call completed. The macro expander enters Lisp code here: the
    /// call is one more machine state, so a macro function's own calls stay
    /// on the frame stack rather than the C++ stack.
    [[nodiscard]] constexpr auto call(function_binding target,
                                      std::span<value const> args) -> outcome;

    /// Returns the heap, so a caller can read the objects a value names.
    [[nodiscard]] constexpr auto store() const -> heap_type const &;

    /// Returns the heap for a caller that builds argument objects, such as a
    /// macro form reflected from source data before @ref call.
    [[nodiscard]] constexpr auto store() -> heap_type &;

    /// Returns how many activations this machine has numbered: the number
    /// the next block, catch or tagbody it enters will take.
    [[nodiscard]] constexpr auto activations() const -> int;

    /// Numbers the activations entered from now on from @p used upward.
    ///
    /// A closure can outlive the machine that made it, in the heap a later
    /// machine is given, and it names the block or tag it captured by that
    /// machine's activation number. A later machine that counted from zero
    /// again would give a live block a number such a closure holds, and an
    /// exit to a block that had already exited would reach the live one. A
    /// machine that goes on from a heap goes on from its count as well.
    /// @pre @p used is at least @ref activations
    constexpr auto continue_activations_from(int used) -> void;

  private:
    using branch_type = typename CoreTree::branch_type;
    using k_args = detail::k_arguments<Limits.call_args + 1>;
    using k_params = detail::k_parameters<Limits.call_args + 1>;
    using frame =
        std::variant<detail::k_if, detail::k_sequence, k_args, detail::k_block,
                     detail::k_return_from, detail::k_protect, k_params,
                     detail::k_assign, detail::k_dynamic, detail::k_defvar,
                     detail::k_catch_tag, detail::k_catch, detail::k_tagbody,
                     detail::k_handlers, detail::k_signal, detail::k_restarts,
                     detail::k_equal, detail::k_walk, detail::k_sort,
                     detail::k_set, detail::k_subst, detail::k_match>;
    using arg_list = foundation::static_vector<value, Limits.call_args + 1>;

    struct invocation {
        function_binding target;
        arg_list args;
    };

    struct leaf_visitor;
    struct branch_visitor;
    struct resume_visitor;
    struct combine_visitor;

    /// Runs the state already loaded until no work remains.
    [[nodiscard]] constexpr auto drive() -> outcome;

    /// Advances the machine one transition.
    constexpr auto step() -> foundation::step_status;

    /// Evaluates the node in control position.
    constexpr auto evaluate() -> void;

    /// Hands the pending outcome to the innermost frame.
    constexpr auto resume() -> void;

    /// Completes the current evaluation with @p o.
    constexpr auto complete(outcome o) -> void;

    /// Schedules @p node for evaluation in @p env.
    constexpr auto go_to(int node, detail::lexical_scope env) -> void;

    /// Pushes @p f, or completes with a diagnosed control-stack overflow.
    /// @return true if the frame was pushed
    [[nodiscard]] constexpr auto push(frame f) -> bool;

    /// Evaluates @p node's children left to right and then combines them;
    /// used by calls and by hermetic pairs alike.
    constexpr auto evaluate_subforms(int node, branch_type const &branch)
        -> void;

    /// Evaluates @p node's children as a body: left to right, for the last
    /// one's value, with the empty body evaluating to `nil`.
    constexpr auto evaluate_body(int node, branch_type const &branch,
                                 detail::lexical_scope env) -> void;

    /// Completes with a diagnosed malformed core tree.
    constexpr auto malformed() -> void;

    /// Combines @p node's already-evaluated subforms @p args.
    constexpr auto combine(int node, arg_list const &args) -> void;

    /// Calls whatever the function slot of @p callee holds.
    constexpr auto call_function(symbol::symbol_id callee, arg_list const &args)
        -> void;

    /// Resolves a name or designator without invoking its function.
    [[nodiscard]] constexpr auto lookup_function(symbol::symbol_id name) const
        -> foundation::result<function_binding>;
    [[nodiscard]] constexpr auto
    resolve_designator(value const &designator) const
        -> foundation::result<function_binding>;

    /// A pending invocation is another machine state, never a recursive call.
    constexpr auto schedule_call(function_binding target, arg_list args)
        -> void;
    constexpr auto invoke(function_binding const &target, arg_list const &args)
        -> void;
    constexpr auto call_designator(value const &designator, arg_list args)
        -> void;
    [[nodiscard]] constexpr auto collect_arguments(auto const &range) const
        -> foundation::result<arg_list>;
    [[nodiscard]] constexpr auto spread_arguments(arg_list const &args) const
        -> foundation::result<arg_list>;
    constexpr auto leave_block(symbol::symbol_id name, int activation,
                               multiple_values payload) -> void;

    /// Exits to the innermost active catch whose tag is EQ to @p tag.
    constexpr auto throw_to(value const &tag, multiple_values payload) -> void;

    /// Signals @p condition from where control is now, without unwinding.
    /// A declined error leaves on the error channel with @p message.
    constexpr auto begin_signal(value condition, detail::signal_kind kind,
                                char const *message) -> void;

    /// Signals an error of type @p type the machine itself found, with slots
    /// @p first and @p second. With no handler to take it, the program
    /// leaves with the diagnostic @p message, as it did before conditions.
    constexpr auto signal_error(condition_type type, value first, value second,
                                char const *message) -> void;

    /// Signals a `type-error` for @p datum, which is not of the type named
    /// @p expected.
    constexpr auto signal_type_error(value datum, std::string_view expected,
                                     char const *message) -> void;

    /// Signals an `arithmetic-error` of type @p type for the builtin @p op
    /// applied to @p args, which become its operation and operands.
    constexpr auto signal_arithmetic_error(condition_type type, builtin_op op,
                                           arg_list const &args,
                                           char const *message) -> void;

    /// Signals the error a function designator that names nothing callable
    /// stands for: an undefined function, or a type error.
    constexpr auto fail_designator(value const &designator,
                                   foundation::parse_error const &why) -> void;

    /// SIGNAL, ERROR or WARN, as @p op says, of the condition @p args
    /// designate.
    constexpr auto raise(builtin_op op, arg_list const &args) -> void;

    /// Establishes the handler cluster @p args[0] and calls the thunk
    /// @p args[1] with it visible.
    constexpr auto establish_handlers(arg_list const &args) -> void;

    /// Tries the next handler of the signal @p f, moves to the next cluster,
    /// or finishes the signal.
    constexpr auto next_handler(detail::k_signal &f) -> void;

    /// Establishes the restarts @p args[0] names, alternating names and
    /// functions, and calls the thunk @p args[1] with them visible.
    constexpr auto establish_restarts(arg_list const &args) -> void;

    /// Establishes a restart named @p name whose invocation returns `nil`
    /// from the operator that established it. Returns false, having
    /// completed with an error, if there is no room for it.
    constexpr auto establish_exit_restart(std::string_view name) -> bool;

    /// Returns the innermost visible restart @p identifier designates: the
    /// restart itself if it is visible, or the innermost one so named.
    [[nodiscard]] constexpr auto find_restart(value const &identifier) const
        -> std::optional<value>;

    /// Returns a list of every visible restart, innermost first.
    [[nodiscard]] constexpr auto compute_restarts()
        -> foundation::result<value>;

    /// INVOKE-RESTART: calls the restart @p args[0] designates with the rest
    /// of @p args, or exits to the frame that established it.
    constexpr auto invoke_restart(arg_list const &args) -> void;

    /// ABORT, CONTINUE, MUFFLE-WARNING, STORE-VALUE or USE-VALUE, as @p op
    /// says: invokes the restart of that name with @p args' value, if any.
    constexpr auto standard_restart(builtin_op op, arg_list const &args)
        -> void;

    /// CERROR: signals the error @p args designate after the first, with a
    /// CONTINUE restart that makes CERROR return `nil`.
    constexpr auto continuable_error(arg_list const &args) -> void;

    /// EQUAL: compares the next pair of @p f, descending into conses.
    constexpr auto compare_next(detail::k_equal &f) -> void;

    /// Finishes the EQUALP comparison @p f of two objects that are not
    /// both conses: arrays element by element, characters ignoring case,
    /// and numbers with `=`.
    constexpr auto compare_leniently(detail::k_equal &f) -> void;

    /// Begins the list operation @p op on @p args, or signals why it
    /// cannot.
    constexpr auto begin_walk(builtin_op op, arg_list const &args) -> void;

    /// The keyword arguments of a list operation, by @ref walk_keyword.
    using walk_keys = std::array<std::optional<value>, 8>;

    /// Reads the keyword arguments of @p args after @p first that @p op
    /// accepts. An odd count or a keyword @p op does not accept signals a
    /// `program-error`, as it does for a closure.
    [[nodiscard]] constexpr auto
    read_walk_keys(builtin_op op, arg_list const &args, int first) const
        -> std::optional<walk_keys>;

    /// Reads the keyword arguments of @p args after @p first: the value of
    /// each of @p names whose bit is set in @p accepted, by position in
    /// @p names. An odd count, or a keyword not accepted, yields nothing
    /// unless `:allow-other-keys` is true.
    template <std::size_t N>
    [[nodiscard]] constexpr auto
    read_keys(arg_list const &args, int first,
              std::array<std::string_view, N> const &names,
              unsigned accepted) const
        -> std::optional<std::array<std::optional<value>, N>>;

    /// The characters of the string designator @p designator: a string's
    /// own, a symbol's name, or the one character a character is. Nothing
    /// if it is none of these. The view is into the heap, the symbol table
    /// or @p designator itself.
    [[nodiscard]] constexpr auto designated_text(value const &designator) const
        -> std::optional<std::string_view>;

    /// Reads the bounds `start` and `end` of a sequence of @p length from
    /// @p start_given and @p end_given, either of them absent. Signals a
    /// `type-error`, and returns nothing, if they are not bounds of it.
    [[nodiscard]] constexpr auto
    read_bounds(std::optional<value> const &start_given,
                std::optional<value> const &end_given, int length)
        -> std::optional<std::pair<int, int>>;

    /// The string builtins that read a symbol's name or keyword arguments:
    /// STRING, MAKE-STRING, STRING= and its relatives, and the case
    /// conversions.
    constexpr auto apply_text(builtin_op op, arg_list const &args) -> void;

    /// PRIN1-TO-STRING, PRINC-TO-STRING, WRITE-TO-STRING and FORMAT: write
    /// text with the printer, in the style the printer variables give, and
    /// return it as a fresh string.
    constexpr auto apply_print(builtin_op op, arg_list const &args) -> void;

    /// WRITE and WRITE-TO-STRING: sets @p style from the keywords in
    /// @p keys, `:escape`, `:base` and `:radix`, and returns false if it
    /// signaled a `type-error` for a base that is not from 2 to 36.
    [[nodiscard]] constexpr auto
    style_from_keys(print_style &style,
                    std::array<std::optional<value>, 4> const &keys) -> bool;

    /// The stream functions: makes, writes to, empties, asks about and
    /// closes a string output stream, as @p op says, with @p args.
    constexpr auto apply_stream(builtin_op op, arg_list const &args) -> void;

    /// The stream @p designator names: a stream itself, or
    /// `*standard-output*` for `nil` or `t`. Nothing after signaling a
    /// `type-error` for anything else.
    [[nodiscard]] constexpr auto designated_stream(value const &designator)
        -> std::optional<value_stream>;

    /// The value of `*standard-output*`. While the variable has none, the
    /// first call makes a string output stream its global value, so a
    /// program's output collects there until it reads it.
    [[nodiscard]] constexpr auto standard_output() -> foundation::result<value>;

    /// Appends @p text to @p stream, and returns false if it signaled an
    /// `error` for a closed stream or the heap is full.
    [[nodiscard]] constexpr auto write_text(value_stream stream,
                                            std::string_view text) -> bool;

    /// Returns true if the next character written to @p stream would start
    /// a line.
    [[nodiscard]] constexpr auto at_line_start(value_stream stream) const
        -> bool;

    /// GET-OUTPUT-STREAM-STRING: completes with the text written to
    /// @p stream as a fresh string, and empties the stream.
    constexpr auto take_output(value_stream stream) -> void;

    /// COERCE: converts a real to a float type, returns an object of a
    /// number type it already has, or of T, and signals a `type-error` for
    /// one it does not have.
    constexpr auto coerce(arg_list const &args) -> void;

    /// COERCE of @p object to the sequence type or CHARACTER @p type, which
    /// @p object is not already of.
    constexpr auto coerce_to_sequence(value const &object, value const &type)
        -> void;

    /// Completes with the elements of the proper list @p elements as a
    /// sequence of the kind @p shape: the list itself, or a fresh vector or
    /// string. With @p owned the list is the machine's own fresh copy, and a
    /// vector may take its cells.
    constexpr auto complete_shaped(sequence_shape shape, value const &elements,
                                   bool owned) -> void;

    /// Starts MAP or MAP-INTO, as @p op says, of @p args.
    constexpr auto begin_map(builtin_op op, arg_list const &args) -> void;

    /// MAP-INTO: stores @p answer in the next place of the walk @p f's
    /// result, and returns false if it signaled instead.
    [[nodiscard]] constexpr auto store_mapped(detail::k_walk &f,
                                              value const &answer) -> bool;

    /// The style `*print-base*` and `*print-radix*` give now, with escaping
    /// as @p escape says, or nothing after signaling a `type-error` for a
    /// base that is not an integer from 2 to 36.
    [[nodiscard]] constexpr auto current_style(bool escape)
        -> std::optional<print_style>;

    /// CONCATENATE: joins the sequences after the result type in @p args.
    constexpr auto apply_concatenate(arg_list const &args) -> void;

    /// FILL: stores the item in @p args at each position of the sequence
    /// between its bounds.
    constexpr auto apply_fill(arg_list const &args) -> void;

    /// REPLACE: stores the elements of the second sequence in @p args, from
    /// its start, into the first, from its start, for as many positions as
    /// the shorter of the two bounded regions holds.
    constexpr auto apply_replace(arg_list const &args) -> void;

    /// NSTRING-UPCASE and its relatives: converts the string in @p args to
    /// @p wanted between its bounds, in place.
    constexpr auto apply_case_in_place(text_case wanted, arg_list const &args)
        -> void;

    /// MAKE-ARRAY of one dimension: makes a vector of the size in @p args,
    /// filled from its keyword arguments.
    constexpr auto apply_make_array(arg_list const &args) -> void;

    /// STRING-TRIM and its relatives: trims the ends @p ends names, left and
    /// right, of the string designator in @p args.
    constexpr auto apply_trim(std::pair<bool, bool> ends, arg_list const &args)
        -> void;

    /// Returns @p args with each string or vector among the @p count
    /// arguments from @p first spelled as a fresh list of its elements, so
    /// that a list walk can visit a vector as it does a list.
    [[nodiscard]] constexpr auto spell_sequences(arg_list const &args,
                                                 int first, int count)
        -> foundation::result<arg_list>;

    /// Returns a fresh list of the elements of the list @p sequence from
    /// @p bounds' start to its end, in reverse if @p reversed.
    [[nodiscard]] constexpr auto bounded_elements(value const &sequence,
                                                  std::pair<int, int> bounds,
                                                  bool reversed)
        -> foundation::result<value>;

    /// SEARCH or MISMATCH: begins the comparison of @p args.
    constexpr auto begin_match(builtin_op op, arg_list const &args) -> void;

    /// Compares the next pair of elements of @p f, or concludes.
    constexpr auto match_next(detail::k_match &f) -> void;

    /// Acts on a key @p f's key function returned.
    constexpr auto match_keyed(detail::k_match &f, value const &answer) -> void;

    /// Acts on whether @p f's current pair of elements matched.
    constexpr auto match_decide(detail::k_match &f, bool matched) -> void;

    /// Visits the next element of @p f, or finishes the walk.
    constexpr auto walk_next(detail::k_walk &f) -> void;

    /// Applies @p f's test or function to the keyed element @p keyed.
    constexpr auto walk_keyed(detail::k_walk &f, value const &keyed) -> void;

    /// Acts on whether the current element of @p f satisfied the test.
    constexpr auto walk_decide(detail::k_walk &f, bool matched) -> void;

    /// Adds @p v to the list @p f is gathering: at the front if the walk
    /// runs backward, otherwise at the end. Returns false, having completed
    /// with an error, if the heap is full.
    [[nodiscard]] constexpr auto walk_collect(detail::k_walk &f, value v)
        -> bool;

    /// Appends @p v to the list whose first cell is @p head and last cell
    /// is @p last. Returns false, having completed with an error, if the
    /// heap is full.
    [[nodiscard]] constexpr auto gather(value &head, cons_ref &last, value v)
        -> bool;

    /// Acts on what @p f's function returned for the current elements.
    constexpr auto walk_called(detail::k_walk &f, value const &answer) -> void;

    /// Reads the test of a list operation from @p given: the function and
    /// whether it is a `:test-not`. Signals a `program-error`, and returns
    /// nothing, if both are given.
    [[nodiscard]] constexpr auto choose_test(walk_keys const &given)
        -> std::optional<std::pair<value, bool>>;

    /// Signals a `type-error` for the first of @p lists that is not a
    /// proper list, and returns false; returns true if they all are. With
    /// @p sequences_too a string or vector passes as well, and an atom that
    /// is none of these is named as not a `sequence`.
    template <class Lists>
    [[nodiscard]] constexpr auto all_proper(Lists const &lists,
                                            bool sequences_too = false) -> bool;

    /// SORT or STABLE-SORT: begins the sort of @p args.
    constexpr auto begin_sort(arg_list const &args) -> void;

    /// Starts @p f's next merge, or its next pass, or finishes the sort.
    constexpr auto sort_next(detail::k_sort &f) -> void;

    /// Compares the first elements of @p f's two runs.
    constexpr auto sort_compare(detail::k_sort &f) -> void;

    /// Returns @p f's sorted list, or stores its elements back into the
    /// string or vector @p f sorts and returns that.
    constexpr auto sort_finish(detail::k_sort &f) -> void;

    /// Acts on what @p f's key or predicate returned.
    constexpr auto sort_answer(detail::k_sort &f, value const &answer) -> void;

    /// Begins the set operation @p op on @p args.
    constexpr auto begin_set(builtin_op op, arg_list const &args) -> void;

    /// Looks for the next element of @p f's first list, or finishes.
    constexpr auto set_next(detail::k_set &f) -> void;

    /// Looks for @p keyed in @p f's second list.
    constexpr auto set_member(detail::k_set &f, value const &keyed) -> void;

    /// Acts on whether @p f found its element in the second list.
    constexpr auto set_decide(detail::k_set &f, bool found) -> void;

    /// SUBST: begins the substitution of @p args.
    constexpr auto begin_subst(arg_list const &args) -> void;

    /// Looks at @p subtree, a subtree of @p f's tree.
    constexpr auto subst_examine(detail::k_subst &f, value const &subtree)
        -> void;

    /// Acts on whether @p f's subtree matched.
    constexpr auto subst_decide(detail::k_subst &f, bool matched) -> void;

    /// Moves @p f on to the next subtree to look at, or finishes.
    constexpr auto subst_advance(detail::k_subst &f) -> void;

    /// MAPCAN: joins the list @p v onto the list @p f is gathering.
    [[nodiscard]] constexpr auto walk_join(detail::k_walk &f, value const &v)
        -> bool;

    /// Ends the walk @p f with what it gathered.
    constexpr auto walk_finish(detail::k_walk &f) -> void;

    /// Pops the walk on top and completes with @p v.
    constexpr auto walk_return(value v) -> void;

    /// Enters the closure @p ref with @p args bound to its parameters.
    constexpr auto enter_closure(closure_ref ref, arg_list const &args) -> void;

    /// Schedules one parameter initializer, or enters the fully bound body.
    constexpr auto bind_next(k_params state) -> void;
    [[nodiscard]] constexpr auto find_keyword(arg_list const &args, int first,
                                              symbol::symbol_id keyword) const
        -> std::optional<value>;
    [[nodiscard]] constexpr auto
    validate_keywords(core::core_lambda const &lambda,
                      arg_list const &args) const -> foundation::result<bool>;
    [[nodiscard]] constexpr auto
    parameter_argument(k_params const &state,
                       core::lambda_parameter const &parameter) const
        -> std::optional<value>;
    [[nodiscard]] constexpr auto bind_argument_tail(k_params const &state)
        -> foundation::result<value>;

    /// Bind one variable, installing a restoration frame for a special.
    [[nodiscard]] constexpr auto
    bind_variable(value env, symbol::symbol_id name, value bound, bool special)
        -> foundation::result<value>;
    constexpr auto restore_dynamic(detail::k_dynamic const &binding) -> void;

    /// Returns @p env extended by binding @p params to @p args pairwise.
    [[nodiscard]] constexpr auto bind_parameters(
        foundation::static_vector<symbol::symbol_id,
                                  core::max_lambda_params> const &params,
        arg_list const &args, value env, core::core_lambda const &lambda)
        -> foundation::result<value>;

    CoreTree const &program_;
    SymbolTable &symbols_;
    standard_symbols known_;
    heap_type store_{};
    /// The continuation, which grows if the heap does.
    using frame_stack =
        std::conditional_t<Limits.grows,
                           kit::foundation::segmented_vector<frame>,
                           foundation::static_vector<frame, Limits.frames>>;
    /// How many frames a continuation that grows allocates first. A block
    /// is cleared when it is allocated, and a machine is made for each call
    /// into an image, so a small call would pay for a large first block.
    /// Each block after the second is twice the one before it, so a deep
    /// recursion still allocates few of them.
    static constexpr int first_frames = 16;
    /// Returns a continuation with no frames in it.
    [[nodiscard]] static constexpr auto no_frames() -> frame_stack;
    frame_stack konts_ = no_frames();
    int control_ = -1;
    detail::lexical_scope env_{};
    std::optional<invocation> call_{};
    int next_activation_ = 0;
    int handlers_ = -1; ///< The innermost visible handler cluster's frame.
    outcome pending_{value{}};
};
// 0b7a5e42-9d3c-4b19-83f4-6e5c2a1b7d04 end

/// Dispatches the alternatives of one leaf. A visitor over a single node's
/// alternatives is the use of @c std::visit the rules permit: it does not
/// drive the recursion, which is the frame stack's job.
template <limits Limits, class CoreTree, class SymbolTable>
struct machine<Limits, CoreTree, SymbolTable>::leaf_visitor {
    machine *self; ///< The machine whose environment and heap to use.

    constexpr auto operator()(core::core_function leaf) const -> outcome;

    constexpr auto operator()(core::core_fixnum leaf) const -> outcome {
        return outcome{value{value_fixnum{leaf.value}}};
    }

    constexpr auto operator()(core::core_character leaf) const -> outcome {
        return outcome{value{value_character{leaf.value}}};
    }

    constexpr auto operator()(core::core_keyword leaf) const -> outcome {
        return outcome{symbol_value(leaf.id)};
    }

    constexpr auto operator()(core::core_quoted_symbol leaf) const -> outcome {
        return outcome{symbol_value(leaf.id)};
    }

    constexpr auto operator()(core::core_nil) const -> outcome {
        return outcome{nil_value(self->known_)};
    }

    constexpr auto operator()(core::core_t) const -> outcome {
        return outcome{symbol_value(self->known_.t)};
    }

    constexpr auto operator()(core::core_string const &leaf) const -> outcome {
        return to_outcome(self->store_.make_string(leaf.view()));
    }

    constexpr auto operator()(core::core_number const &leaf) const -> outcome {
        if (leaf.floating) {
            // The reader classified the spelling as a float, so it reads,
            // unless it is too large for its format. SBCL's reader refuses
            // such a literal before the program runs, so this is a plain
            // error, which no handler sees.
            auto const x = parse_float(leaf.view());
            if (!x) {
                return foundation::parse_error{{},
                                               "float literal is too large"};
            }
            return outcome{detail::float_value(*x)};
        }
        // The reader classified the spelling as an integer outside the
        // fixnum range or as a ratio, so it reads, unless its denominator
        // is zero.
        auto const r = rational::parse(leaf.view(), leaf.radix);
        if (!r) {
            return foundation::parse_error{{}, "malformed rational literal"};
        }
        return to_outcome(detail::rational_value(*r, self->store_));
    }

    constexpr auto operator()(core::core_variable leaf) const -> outcome {
        auto bound = leaf.special
                         ? self->symbols_.value(leaf.id)
                         : environment::lookup(self->store_,
                                               self->env_.variables, leaf.id);
        if (!bound) {
            bound = self->symbols_.value(leaf.id);
        }
        if (!bound) {
            bound = detail::unbound_constant(self->symbols_.name(leaf.id));
        }
        if (!bound) {
            bound = print_variable_default(self->symbols_.name(leaf.id),
                                           self->known_);
        }
        if (!bound && self->symbols_.name(leaf.id) == "*STANDARD-OUTPUT*") {
            auto const made = self->standard_output();
            if (!made.has_value()) {
                return outcome{made.error()};
            }
            bound = made.value();
        }
        if (!bound) {
            // Signaling pushes a frame and leaves the machine's own pending
            // outcome to resume it; returning that outcome keeps it.
            self->signal_error(condition_type::unbound_variable,
                               symbol_value(leaf.id), nil_value(self->known_),
                               "unbound variable");
            return self->pending_;
        }
        return outcome{*bound};
    }
};

/// Dispatches the alternatives of one branch tag: what a compound form
/// does when it is reached in control position.
template <limits Limits, class CoreTree, class SymbolTable>
struct machine<Limits, CoreTree, SymbolTable>::branch_visitor {
    machine *self;             ///< The machine to advance.
    int node;                  ///< The node being evaluated.
    branch_type const &branch; ///< Its tag and children.

    constexpr auto operator()(core::core_assign tag) const -> void {
        if (branch.children.size() != 1 || !tag.name.valid()) {
            self->malformed();
            return;
        }
        if (self->push(
                frame{detail::k_assign{tag.name, tag.special, self->env_}})) {
            self->go_to(branch.children[0], self->env_);
        }
    }

    constexpr auto operator()(core::core_defvar tag) const -> void {
        if (!tag.name.valid() || branch.children.size() > 1 ||
            (tag.always && branch.children.empty())) {
            self->malformed();
            return;
        }
        self->symbols_.proclaim_special(tag.name);
        if (branch.children.empty() ||
            (!tag.always && self->symbols_.value(tag.name))) {
            self->complete(outcome{symbol_value(tag.name)});
            return;
        }
        if (self->push(frame{detail::k_defvar{tag.name}})) {
            self->go_to(branch.children[0], self->env_);
        }
    }

    constexpr auto operator()(core::core_invoke) const -> void;

    constexpr auto operator()(core::core_call) const -> void {
        self->evaluate_subforms(node, branch);
    }

    constexpr auto operator()(core::core_cons) const -> void {
        self->evaluate_subforms(node, branch);
    }

    constexpr auto operator()(core::core_vector) const -> void {
        self->evaluate_subforms(node, branch);
    }

    constexpr auto operator()(core::core_if) const -> void {
        if (branch.children.size() < 2) {
            self->malformed();
            return;
        }
        if (self->push(frame{detail::k_if{node, self->env_}})) {
            self->go_to(branch.children[0], self->env_);
        }
    }

    constexpr auto operator()(core::core_progn) const -> void {
        self->evaluate_body(node, branch, self->env_);
    }

    constexpr auto operator()(core::core_block tag) const -> void;

    constexpr auto operator()(core::core_return_from tag) const -> void;

    constexpr auto operator()(core::core_unwind_protect) const -> void {
        if (branch.children.empty()) {
            self->malformed();
            return;
        }
        if (self->push(frame{
                detail::k_protect{node, self->env_, 0, outcome{value{}}}})) {
            self->go_to(branch.children[0], self->env_);
        }
    }

    constexpr auto operator()(core::core_catch) const -> void {
        if (branch.children.size() != 2) {
            self->malformed();
            return;
        }
        if (self->push(frame{detail::k_catch_tag{node, self->env_}})) {
            self->go_to(branch.children[0], self->env_);
        }
    }

    constexpr auto operator()(core::core_throw) const -> void {
        self->evaluate_subforms(node, branch);
    }

    constexpr auto operator()(core::core_tagbody tag) const -> void;

    constexpr auto operator()(core::core_defun tag) const -> void {
        if (branch.children.empty()) {
            self->malformed();
            return;
        }
        auto const made = self->store_.make_closure(
            branch.children[0], self->env_.variables, self->env_.blocks);
        if (!made.has_value()) {
            self->complete(outcome{made.error()});
            return;
        }
        self->symbols_.set_function(tag.name, function_binding{made.value()});
        // A global function definition replaces a macro of the same name.
        self->symbols_.clear_macro(tag.name);
        self->complete(outcome{symbol_value(tag.name)});
    }

    constexpr auto operator()(core::core_lambda const &) const -> void;
};

/// Dispatches the alternatives of one branch tag again, this time for a
/// node whose subforms have all been evaluated.
template <limits Limits, class CoreTree, class SymbolTable>
struct machine<Limits, CoreTree, SymbolTable>::combine_visitor {
    machine *self;        ///< The machine to advance.
    arg_list const &args; ///< The subform values, left to right.

    constexpr auto operator()(core::core_invoke) const -> void;

    constexpr auto operator()(core::core_call tag) const -> void {
        self->call_function(tag.callee, args);
    }

    constexpr auto operator()(core::core_cons) const -> void {
        if (args.size() != 2) {
            self->malformed();
            return;
        }
        self->complete(to_outcome(self->store_.cons(args[0], args[1])));
    }

    constexpr auto operator()(core::core_vector) const -> void {
        self->complete(
            detail::make_vector_of(self->store_, args, self->known_));
    }

    constexpr auto operator()(core::core_throw) const -> void {
        if (args.empty() || args.size() > multiple_values_limit + 1) {
            self->malformed();
            return;
        }
        multiple_values::list carried;
        carried.append_range(args | std::views::drop(1));
        self->throw_to(args[0],
                       multiple_values{carried, nil_value(self->known_)});
    }

    constexpr auto operator()(core::core_catch) const -> void { unreachable(); }
    constexpr auto operator()(core::core_tagbody) const -> void {
        unreachable();
    }
    constexpr auto operator()(core::core_assign) const -> void {
        unreachable();
    }
    constexpr auto operator()(core::core_defvar) const -> void {
        unreachable();
    }
    constexpr auto operator()(core::core_if) const -> void { unreachable(); }
    constexpr auto operator()(core::core_progn) const -> void { unreachable(); }
    constexpr auto operator()(core::core_block) const -> void { unreachable(); }
    constexpr auto operator()(core::core_lambda const &) const -> void {
        unreachable();
    }
    constexpr auto operator()(core::core_defun) const -> void { unreachable(); }
    constexpr auto operator()(core::core_return_from) const -> void {
        unreachable();
    }
    constexpr auto operator()(core::core_unwind_protect) const -> void {
        unreachable();
    }

  private:
    /// Calls, throws and hermetic pairs evaluate all their subforms first;
    /// every other tag is driven by a frame of its own and never reaches
    /// here. Diagnosed rather than asserted, so a future tag that forgets to
    /// say which it is fails loudly and survivably.
    constexpr auto unreachable() const -> void {
        self->complete(outcome{foundation::parse_error{
            {}, "this form does not combine evaluated subforms"}});
    }
};

/// Hands the pending outcome to the innermost frame, which decides what to
/// do with each of the three channels.
template <limits Limits, class CoreTree, class SymbolTable>
struct machine<Limits, CoreTree, SymbolTable>::resume_visitor {
    machine *self; ///< The machine to advance.

    constexpr auto operator()(detail::k_if const &f) const -> void {
        auto const &children = self->program_.branch(f.node).children;
        detail::lexical_scope const env = f.env;
        bool const took_else =
            self->pending_.is_value() &&
            is_false(self->pending_.as_value(), self->known_);
        bool const has_value = self->pending_.is_value();
        int const arm = !has_value            ? -1
                        : !took_else          ? children[1]
                        : children.size() > 2 ? children[2]
                                              : -1;
        self->konts_.pop_back();
        if (!has_value) {
            return; // an error or an unwind passes through untouched
        }
        if (arm < 0) {
            self->complete(outcome{nil_value(self->known_)});
            return;
        }
        self->go_to(arm, env);
    }

    constexpr auto operator()(detail::k_sequence &f) const -> void {
        auto const &children = self->program_.branch(f.node).children;
        if (!self->pending_.is_value() || f.next >= children.size()) {
            self->konts_.pop_back();
            return;
        }
        int const next = f.next;
        ++f.next;
        self->go_to(children[next], f.env);
    }

    constexpr auto operator()(k_args &f) const -> void {
        if (!self->pending_.is_value()) {
            self->konts_.pop_back();
            return;
        }
        auto const &branch = self->program_.branch(f.node);
        auto const incoming =
            detail::takes_all_values(branch.tag, f.next - 1)
                ? self->pending_.as_values().all()
                : std::span<value const>{&self->pending_.as_value(), 1};
        if (f.collected.size() + static_cast<int>(incoming.size()) >
            f.collected.capacity()) {
            self->konts_.pop_back();
            self->complete(outcome{
                foundation::parse_error{{}, "too many arguments in one call"}});
            return;
        }
        f.collected.append_range(incoming);
        auto const &children = branch.children;
        if (f.next < children.size()) {
            int const next = f.next;
            ++f.next;
            self->go_to(children[next], f.env);
            return;
        }
        int const node = f.node;
        arg_list const args = f.collected;
        self->konts_.pop_back();
        self->combine(node, args);
    }

    constexpr auto operator()(k_params const &f) const -> void {
        k_params state = f;
        self->konts_.pop_back();
        if (!self->pending_.is_value()) {
            return;
        }
        auto const &lambda =
            std::get<core::core_lambda>(self->program_.branch(state.node).tag);
        auto const &parameter = lambda.bindings[state.next];
        bool const supplied =
            self->parameter_argument(state, parameter).has_value();
        auto const bound = foundation::and_then(
            self->bind_variable(
                state.env.variables, parameter.name, self->pending_.as_value(),
                std::ranges::contains(lambda.specials, parameter.name)),
            [&](value scope) -> foundation::result<value> {
                if (!parameter.supplied.valid()) {
                    return scope;
                }
                return self->bind_variable(
                    scope, parameter.supplied,
                    supplied ? symbol_value(self->known_.t)
                             : nil_value(self->known_),
                    std::ranges::contains(lambda.specials, parameter.supplied));
            });
        if (!bound.has_value()) {
            self->complete(outcome{bound.error()});
            return;
        }
        state.env.variables = bound.value();
        ++state.next;
        self->bind_next(std::move(state));
    }

    // ceb78089-417c-4b88-8dac-60950f2cae4d
    constexpr auto operator()(detail::k_assign const &f) const -> void {
        auto const name = f.name;
        auto const scope = f.env;
        bool const special = f.special;
        self->konts_.pop_back();
        if (!self->pending_.is_value()) {
            return;
        }
        value const bound = self->pending_.as_value();
        if (special ||
            !environment::assign(self->store_, scope.variables, name, bound)) {
            self->symbols_.set_value(name, bound);
        }
        self->complete(outcome{bound});
    }
    // ceb78089-417c-4b88-8dac-60950f2cae4d end

    constexpr auto operator()(detail::k_dynamic const &f) const -> void {
        auto const saved = f;
        self->konts_.pop_back();
        self->restore_dynamic(saved);
    }
    constexpr auto operator()(detail::k_defvar const &f) const -> void {
        auto const name = f.name;
        self->konts_.pop_back();
        if (self->pending_.is_value()) {
            self->symbols_.set_value(name, self->pending_.as_value());
            self->complete(outcome{symbol_value(name)});
        }
    }

    constexpr auto operator()(detail::k_block const &f) const -> void {
        int const activation = f.activation;
        self->konts_.pop_back();
        if (self->pending_.is_unwind() &&
            self->pending_.as_unwind().activation == activation) {
            // Aimed at this block: the unwind lands and becomes a value.
            self->complete(outcome{self->pending_.as_unwind().payload});
        }
    }

    constexpr auto operator()(detail::k_return_from const &f) const -> void {
        symbol::symbol_id const name = f.name;
        int const activation = f.activation;
        self->konts_.pop_back();
        if (!self->pending_.is_value()) {
            return;
        }
        self->leave_block(name, activation, self->pending_.as_values());
    }

    constexpr auto operator()(detail::k_catch_tag const &f) const -> void {
        auto const waiting = f;
        self->konts_.pop_back();
        if (!self->pending_.is_value()) {
            return;
        }
        int const activation = self->next_activation_++;
        if (self->push(frame{
                detail::k_catch{self->pending_.as_value(), activation}})) {
            self->go_to(self->program_.branch(waiting.node).children[1],
                        waiting.env);
        }
    }

    constexpr auto operator()(detail::k_catch const &f) const -> void {
        int const activation = f.activation;
        self->konts_.pop_back();
        if (self->pending_.is_unwind() &&
            self->pending_.as_unwind().activation == activation) {
            self->complete(outcome{self->pending_.as_unwind().payload});
        }
    }

    constexpr auto operator()(detail::k_tagbody &f) const -> void {
        auto const &children = self->program_.branch(f.node).children;
        if (self->pending_.is_unwind() &&
            self->pending_.as_unwind().activation == f.activation) {
            auto const *target = std::get_if<value_fixnum>(
                &self->pending_.as_unwind().payload.primary());
            if (target == nullptr || target->value < 0) {
                self->konts_.pop_back();
                self->malformed();
                return;
            }
            f.next = target->value;
        } else if (!self->pending_.is_value()) {
            self->konts_.pop_back();
            return;
        }
        if (f.next >= children.size()) {
            self->konts_.pop_back();
            self->complete(outcome{nil_value(self->known_)});
            return;
        }
        int const next = f.next;
        ++f.next;
        self->go_to(children[next], f.env);
    }

    constexpr auto operator()(detail::k_handlers const &f) const -> void {
        int const outer = f.outer;
        self->konts_.pop_back();
        self->handlers_ = outer;
    }

    constexpr auto operator()(detail::k_signal &f) const -> void {
        if (!self->pending_.is_value()) {
            // A handler transferred control, or failed: the signal is over.
            int const saved = f.saved;
            self->konts_.pop_back();
            self->handlers_ = saved;
            return;
        }
        self->next_handler(f);
    }

    constexpr auto operator()(detail::k_restarts const &f) const -> void {
        int const activation = f.activation;
        self->konts_.pop_back();
        if (activation >= 0 && self->pending_.is_unwind() &&
            self->pending_.as_unwind().activation == activation) {
            // One of this frame's own restarts was invoked.
            self->complete(outcome{nil_value(self->known_)});
        }
    }

    constexpr auto operator()(detail::k_equal &f) const -> void {
        if (!self->pending_.is_value() ||
            is_false(self->pending_.as_value(), self->known_)) {
            // A difference was found, or the frame stack overflowed.
            self->konts_.pop_back();
            return;
        }
        self->compare_next(f);
    }

    constexpr auto operator()(detail::k_walk &f) const -> void {
        if (!self->pending_.is_value()) {
            self->konts_.pop_back();
            return;
        }
        value const answer = self->pending_.as_value();
        switch (f.stage) {
        case detail::walk_stage::advance:
            self->walk_next(f);
            return;
        case detail::walk_stage::key:
            self->walk_keyed(f, answer);
            return;
        case detail::walk_stage::test:
            self->walk_decide(f, is_false(answer, self->known_) == f.negate);
            return;
        case detail::walk_stage::call:
            self->walk_called(f, answer);
            return;
        case detail::walk_stage::empty:
            self->walk_return(answer);
            return;
        }
    }

    constexpr auto operator()(detail::k_sort &f) const -> void {
        if (!self->pending_.is_value()) {
            self->konts_.pop_back();
            return;
        }
        self->sort_answer(f, self->pending_.as_value());
    }

    constexpr auto operator()(detail::k_set &f) const -> void {
        if (!self->pending_.is_value()) {
            self->konts_.pop_back();
            return;
        }
        value const answer = self->pending_.as_value();
        if (f.stage == detail::set_stage::key) {
            self->set_member(f, answer);
            return;
        }
        self->set_decide(f, !is_false(answer, self->known_));
    }

    constexpr auto operator()(detail::k_match &f) const -> void {
        if (!self->pending_.is_value()) {
            self->konts_.pop_back();
            return;
        }
        value const answer = self->pending_.as_value();
        if (f.stage == detail::match_stage::test) {
            self->match_decide(f, is_false(answer, self->known_) == f.negate);
            return;
        }
        self->match_keyed(f, answer);
    }

    constexpr auto operator()(detail::k_subst &f) const -> void {
        if (!self->pending_.is_value()) {
            self->konts_.pop_back();
            return;
        }
        value const answer = self->pending_.as_value();
        if (f.stage == detail::subst_stage::key) {
            f.stage = detail::subst_stage::test;
            arg_list args;
            args.push_back(f.item);
            args.push_back(answer);
            self->call_designator(f.test, std::move(args));
            return;
        }
        self->subst_decide(f, is_false(answer, self->known_) == f.negate);
    }

    constexpr auto operator()(detail::k_protect &f) const -> void {
        auto const &children = self->program_.branch(f.node).children;
        if (f.stage == 0) {
            f.saved = self->pending_;
        } else if (!self->pending_.is_value()) {
            // A transfer out of a cleanup form replaces what it was
            // cleaning up after; nothing is left to re-emit.
            self->konts_.pop_back();
            return;
        }
        int const next = f.stage + 1;
        if (next < children.size()) {
            f.stage = next;
            self->go_to(children[next], f.env);
            return;
        }
        outcome const saved = f.saved;
        self->konts_.pop_back();
        self->complete(saved);
    }
};

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::leaf_visitor::operator()(
    core::core_function leaf) const -> outcome {
    auto const target = self->lookup_function(leaf.id);
    if (!target.has_value()) {
        self->fail_designator(symbol_value(leaf.id), target.error());
        return self->pending_;
    }
    return outcome{value{value_function{target.value()}}};
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::branch_visitor::operator()(
    core::core_invoke) const -> void {
    self->evaluate_subforms(node, branch);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::branch_visitor::operator()(
    core::core_lambda const &) const -> void {
    self->complete(to_outcome(foundation::fmap(
        [](closure_ref ref) { return value{value_function{ref}}; },
        self->store_.make_closure(node, self->env_.variables,
                                  self->env_.blocks))));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::branch_visitor::operator()(
    core::core_block tag) const -> void {
    int const activation = self->next_activation_++;
    auto const extended =
        environment::extend(self->store_, self->env_.blocks, tag.name,
                            value{value_fixnum{activation}});
    if (!extended.has_value()) {
        self->complete(outcome{extended.error()});
        return;
    }
    if (self->push(frame{detail::k_block{tag.name, activation}})) {
        self->evaluate_body(
            node, branch,
            detail::lexical_scope{self->env_.variables, extended.value()});
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::branch_visitor::operator()(
    core::core_tagbody tag) const -> void {
    int const activation = self->next_activation_++;
    auto const extended =
        environment::extend(self->store_, self->env_.blocks, tag.name,
                            value{value_fixnum{activation}});
    if (!extended.has_value()) {
        self->complete(outcome{extended.error()});
        return;
    }
    if (self->push(frame{detail::k_tagbody{
            node, detail::lexical_scope{self->env_.variables, extended.value()},
            0, activation}})) {
        // Resuming the frame with any value runs its first statement.
        self->complete(outcome{nil_value(self->known_)});
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::branch_visitor::operator()(
    core::core_return_from tag) const -> void {
    auto const binding =
        environment::lookup(self->store_, self->env_.blocks, tag.name);
    int const activation =
        binding ? std::get<value_fixnum>(*binding).value : -1;
    if (branch.children.empty()) {
        self->leave_block(tag.name, activation, nil_value(self->known_));
        return;
    }
    if (self->push(frame{detail::k_return_from{tag.name, activation}})) {
        self->go_to(branch.children[0], self->env_);
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::combine_visitor::operator()(
    core::core_invoke tag) const -> void {
    if (args.empty()) {
        self->malformed();
        return;
    }
    auto const collected =
        tag.callee_last
            ? self->collect_arguments(args | std::views::take(args.size() - 1))
            : self->collect_arguments(args | std::views::drop(1));
    if (!collected.has_value()) {
        self->complete(outcome{collected.error()});
        return;
    }
    self->call_designator(args[tag.callee_last ? args.size() - 1 : 0],
                          collected.value());
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::lookup_function(
    symbol::symbol_id name) const -> foundation::result<function_binding> {
    auto const &slot = symbols_.function(name);
    if (!slot) {
        return foundation::parse_error{{}, "undefined function"};
    }
    return *slot;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::resolve_designator(
    value const &designator) const -> foundation::result<function_binding> {
    if (auto const *function = std::get_if<value_function>(&designator)) {
        return function->target;
    }
    if (auto const *symbol = std::get_if<value_symbol>(&designator)) {
        return lookup_function(symbol->id);
    }
    return foundation::parse_error{{},
                                   "argument must be a function designator"};
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::schedule_call(function_binding target,
                                                      arg_list args) -> void {
    if (args.size() > Limits.call_args) {
        complete(outcome{
            foundation::parse_error{{}, "too many arguments in one call"}});
        return;
    }
    control_ = -1;
    call_ = invocation{std::move(target), std::move(args)};
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::call_designator(value const &designator,
                                                        arg_list args) -> void {
    auto const target = resolve_designator(designator);
    if (!target.has_value()) {
        fail_designator(designator, target.error());
        return;
    }
    schedule_call(target.value(), std::move(args));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::collect_arguments(
    auto const &range) const -> foundation::result<arg_list> {
    return foundation::fold_left_short(
        range, arg_list{},
        [](arg_list collected,
           value const &argument) -> foundation::result<arg_list> {
            if (collected.size() >= Limits.call_args) {
                return foundation::parse_error{
                    {}, "too many arguments in one call"};
            }
            collected.push_back(argument);
            return collected;
        });
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::spread_arguments(
    arg_list const &args) const -> foundation::result<arg_list> {
    struct spread {
        arg_list collected;
        value tail;
    };
    return foundation::and_then(
        collect_arguments(args | std::views::drop(1) |
                          std::views::take(args.size() - 2)),
        [this, &args](arg_list prefix) -> foundation::result<arg_list> {
            value const tail = args[args.size() - 1];
            return foundation::and_then(
                foundation::fold_left_short(
                    store_.list(tail), spread{std::move(prefix), tail},
                    [this](spread state,
                           value const &element) -> foundation::result<spread> {
                        if (state.collected.size() >= Limits.call_args) {
                            return foundation::parse_error{
                                {}, "too many arguments in one call"};
                        }
                        state.collected.push_back(element);
                        state.tail = store_.cell(as_cons(state.tail)).cdr;
                        return state;
                    }),
                [this](spread const &state) -> foundation::result<arg_list> {
                    if (!is_false(state.tail, known_)) {
                        return foundation::parse_error{
                            {}, "apply requires a proper final list"};
                    }
                    return state.collected;
                });
        });
}

// 95fa9c36-2d2e-42ea-8f72-41c1ff12dde0
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::invoke(function_binding const &target,
                                               arg_list const &args) -> void {
    auto const *op = std::get_if<builtin_op>(&target);
    if (op == nullptr) {
        enter_closure(std::get<closure_ref>(target), args);
        return;
    }
    if (auto const arity = arity_of(*op);
        !detail::arity_ok(args, arity.least, arity.most)) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), arity_message(*op));
        return;
    }
    switch (*op) {
    case builtin_op::gensym:
        complete(to_outcome(make_gensym(args, store_, symbols_)));
        return;
    case builtin_op::signal:
    case builtin_op::error:
    case builtin_op::warn:
        raise(*op, args);
        return;
    case builtin_op::handler_bind:
        establish_handlers(args);
        return;
    case builtin_op::restart_bind:
        establish_restarts(args);
        return;
    case builtin_op::compute_restarts:
        complete(to_outcome(compute_restarts()));
        return;
    case builtin_op::find_restart:
        complete(outcome{find_restart(args[0]).value_or(nil_value(known_))});
        return;
    case builtin_op::invoke_restart:
        invoke_restart(args);
        return;
    case builtin_op::abort:
    case builtin_op::continue_:
    case builtin_op::muffle_warning:
    case builtin_op::store_value:
    case builtin_op::use_value:
        standard_restart(*op, args);
        return;
    case builtin_op::cerror:
        continuable_error(args);
        return;
    case builtin_op::equal:
    case builtin_op::equalp:
        if (push(frame{detail::k_equal{args[0], args[1],
                                       *op == builtin_op::equalp}})) {
            complete(outcome{boolean_value(true, known_)});
        }
        return;
    case builtin_op::make_condition:
        complete(to_outcome(make_condition(store_, args, known_, symbols_)));
        return;
    case builtin_op::typep:
        if (auto const holds =
                numeric_typep(args[0], args[1], symbols_).or_else([&] {
                    return object_typep(args[0], args[1], known_, symbols_);
                })) {
            complete(outcome{boolean_value(*holds, known_)});
            return;
        }
        complete(to_outcome(foundation::fmap(
            [this](bool holds) { return boolean_value(holds, known_); },
            condition_typep(args[0], args[1], known_, symbols_))));
        return;
    case builtin_op::type_of:
        complete(to_outcome(foundation::fmap(
            [](symbol::symbol_id id) { return symbol_value(id); },
            symbol::intern_checked(symbols_,
                                   type_name_of(args[0], known_, symbols_)))));
        return;
    case builtin_op::coerce:
        coerce(args);
        return;
    case builtin_op::map_:
    case builtin_op::map_into:
        begin_map(*op, args);
        return;
    case builtin_op::funcall:
    case builtin_op::apply:
        break;
    default: {
        if (walks_list(*op)) {
            begin_walk(*op, args);
            return;
        }
        if (reads_names(*op)) {
            apply_text(*op, args);
            return;
        }
        if (prints(*op)) {
            apply_print(*op, args);
            return;
        }
        if (streams(*op)) {
            apply_stream(*op, args);
            return;
        }
        auto applied = apply_builtin(*op, args, store_, known_);
        if (applied.is_error()) {
            if (auto const failure =
                    argument_type_failure(*op, args, store_, known_)) {
                signal_type_error(failure->datum, failure->expected,
                                  applied.as_error().message);
                return;
            }
            if (auto const type = arithmetic_failure(*op, args, store_)) {
                signal_arithmetic_error(*type, *op, args,
                                        applied.as_error().message);
                return;
            }
        }
        complete(std::move(applied));
        return;
    }
    }
    auto const collected = *op == builtin_op::apply
                               ? spread_arguments(args)
                               : collect_arguments(args | std::views::drop(1));
    if (!collected.has_value()) {
        complete(outcome{collected.error()});
        return;
    }
    call_designator(args[0], collected.value());
}

// 95fa9c36-2d2e-42ea-8f72-41c1ff12dde0 end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::leave_block(
    symbol::symbol_id name, int activation, multiple_values payload) -> void {
    if (activation >= 0 &&
        !std::ranges::any_of(konts_, [activation](frame const &f) {
            auto const *block = std::get_if<detail::k_block>(&f);
            auto const *tagbody = std::get_if<detail::k_tagbody>(&f);
            return (block != nullptr && block->activation == activation) ||
                   (tagbody != nullptr && tagbody->activation == activation);
        })) {
        signal_error(condition_type::control_error, nil_value(known_),
                     nil_value(known_),
                     "nonlocal exit: target has already exited");
        return;
    }
    complete(outcome{unwind{name, std::move(payload), activation}});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::throw_to(
    value const &tag, multiple_values payload) -> void {
    auto const active = konts_ | std::views::reverse;
    auto const found = std::ranges::find_if(active, [&tag](frame const &f) {
        auto const *waiting = std::get_if<detail::k_catch>(&f);
        return waiting != nullptr && waiting->tag == tag;
    });
    if (found == active.end()) {
        // Signaled here, before anything unwinds, so a handler sees the
        // cleanups between the throw and the top still pending.
        signal_error(condition_type::control_error, nil_value(known_),
                     nil_value(known_), "throw: no catch for tag");
        return;
    }
    complete(outcome{unwind{
        {}, std::move(payload), std::get<detail::k_catch>(*found).activation}});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr machine<Limits, CoreTree, SymbolTable>::machine(
    CoreTree const &program, SymbolTable &symbols, standard_symbols known)
    : program_{program}, symbols_{symbols}, known_{known},
      env_{nil_value(known), nil_value(known)}, pending_{nil_value(known)} {}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::store() const
    -> heap_type const & {
    return store_;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::store() -> heap_type & {
    return store_;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::activations() const
    -> int {
    return next_activation_;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::continue_activations_from(int used)
    -> void {
    next_activation_ = used;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::complete(outcome o)
    -> void {
    control_ = -1;
    call_.reset();
    pending_ = std::move(o);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::go_to(
    int node, detail::lexical_scope env) -> void {
    control_ = node;
    env_ = std::move(env);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::push(frame f) -> bool {
    if (konts_.size() >= konts_.capacity()) {
        complete(
            outcome{foundation::parse_error{{}, "control stack overflow"}});
        return false;
    }
    konts_.push_back(std::move(f));
    return true;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::step()
    -> foundation::step_status {
    if (call_) {
        invocation const next = std::move(*call_);
        call_.reset();
        invoke(next.target, next.args);
        return foundation::step_status::running;
    }
    if (control_ >= 0) {
        evaluate();
        return foundation::step_status::running;
    }
    if (konts_.empty()) {
        return foundation::step_status::done;
    }
    resume();
    return foundation::step_status::running;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::evaluate() -> void {
    int const node = control_;
    control_ = -1;
    if (program_.is_leaf(node)) {
        pending_ = std::visit(leaf_visitor{this}, program_.leaf(node));
        return;
    }
    auto const &branch = program_.branch(node);
    std::visit(branch_visitor{this, node, branch}, branch.tag);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::resume() -> void {
    std::visit(resume_visitor{this}, konts_[konts_.size() - 1]);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::evaluate_subforms(
    int node, branch_type const &branch) -> void {
    int const callee =
        std::holds_alternative<core::core_invoke>(branch.tag) ? 1 : 0;
    if (branch.children.size() > Limits.call_args + callee) {
        complete(outcome{
            foundation::parse_error{{}, "too many arguments in one call"}});
        return;
    }
    if (branch.children.empty()) {
        combine(node, arg_list{});
        return;
    }
    if (push(frame{k_args{node, env_, 1, {}}})) {
        go_to(branch.children[0], env_);
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::evaluate_body(
    int node, branch_type const &branch, detail::lexical_scope env) -> void {
    if (branch.children.empty()) {
        complete(outcome{nil_value(known_)});
        return;
    }
    if (branch.children.size() > 1 &&
        !push(frame{detail::k_sequence{node, env, 1}})) {
        return;
    }
    go_to(branch.children[0], std::move(env));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::malformed() -> void {
    complete(outcome{foundation::parse_error{{}, "malformed core tree"}});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::combine(int node, arg_list const &args)
    -> void {
    std::visit(combine_visitor{this, args}, program_.branch(node).tag);
}

// 7fb628ca-8a1d-4af4-ac88-3a05726e237f
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::call_function(
    symbol::symbol_id callee, arg_list const &args) -> void {
    auto const target = lookup_function(callee);
    if (!target.has_value()) {
        fail_designator(symbol_value(callee), target.error());
        return;
    }
    schedule_call(target.value(), args);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::enter_closure(
    closure_ref ref, arg_list const &args) -> void {
    closure const entered = store_.closure_at(ref);
    auto const &definition = program_.branch(entered.lambda_node);
    auto const *lambda = std::get_if<core::core_lambda>(&definition.tag);
    if (lambda == nullptr || definition.children.empty()) {
        complete(outcome{
            foundation::parse_error{{}, "malformed function definition"}});
        return;
    }
    if (args.size() < lambda->params.size() ||
        (!lambda->rest.valid() && !lambda->has_key &&
         args.size() > lambda->params.size() + lambda->optional_count)) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "wrong number of arguments");
        return;
    }
    auto const bound =
        bind_parameters(lambda->params, args, entered.env, *lambda);
    if (!bound.has_value()) {
        complete(outcome{bound.error()});
        return;
    }
    bind_next(k_params{entered.lambda_node,
                       detail::lexical_scope{bound.value(), entered.blocks},
                       args, 0});
}
// 7fb628ca-8a1d-4af4-ac88-3a05726e237f end

// 485a81ed-5f4c-43a1-9d7a-b29e8ec4a95b
// 1823f249-cc21-4e8d-b9f3-6da0c78da9e2
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::find_keyword(
    arg_list const &args, int first, symbol::symbol_id keyword) const
    -> std::optional<value> {
    auto const pairs = args | std::views::drop(first) | std::views::chunk(2);
    auto const found = std::ranges::find_if(pairs, [&](auto const &pair) {
        return is_symbol(*pair.begin(), keyword);
    });
    if (found == pairs.end()) {
        return std::nullopt;
    }
    auto const pair = *found;
    return *std::next(pair.begin());
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::validate_keywords(
    core::core_lambda const &lambda, arg_list const &args) const
    -> foundation::result<bool> {
    if (!lambda.has_key) {
        return true;
    }
    int const first =
        std::min(args.size(), lambda.params.size() + lambda.optional_count);
    if ((args.size() - first) % 2 != 0) {
        return foundation::parse_error{{}, "odd number of keyword arguments"};
    }
    auto const allow_id = symbols_.find(":ALLOW-OTHER-KEYS");
    auto const allowed = allow_id ? find_keyword(args, first, *allow_id)
                                  : std::optional<value>{};
    if (lambda.allow_other_keys || (allowed && !is_false(*allowed, known_))) {
        return true;
    }
    auto const pairs = args | std::views::drop(first) | std::views::chunk(2);
    bool const recognized = std::ranges::all_of(pairs, [&](auto const &pair) {
        auto const &name = *pair.begin();
        return (allow_id && is_symbol(name, *allow_id)) ||
               std::ranges::any_of(lambda.bindings, [&](auto const &parameter) {
                   return parameter.kind == core::parameter_kind::keyword &&
                          is_symbol(name, parameter.keyword);
               });
    });
    if (!recognized) {
        return foundation::parse_error{{}, "unrecognized keyword argument"};
    }
    return true;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::parameter_argument(
    k_params const &state, core::lambda_parameter const &parameter) const
    -> std::optional<value> {
    auto const &lambda =
        std::get<core::core_lambda>(program_.branch(state.node).tag);
    if (parameter.kind == core::parameter_kind::optional) {
        int const index = lambda.params.size() + state.next;
        return index < state.args.size()
                   ? std::optional<value>{state.args[index]}
                   : std::nullopt;
    }
    if (parameter.kind == core::parameter_kind::keyword) {
        return find_keyword(state.args,
                            lambda.params.size() + lambda.optional_count,
                            parameter.keyword);
    }
    return std::nullopt;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::bind_argument_tail(
    k_params const &state) -> foundation::result<value> {
    auto const &lambda =
        std::get<core::core_lambda>(program_.branch(state.node).tag);
    if (!lambda.rest.valid()) {
        return state.env.variables;
    }
    auto const rest = foundation::fold_left_short(
        state.args |
            std::views::drop(lambda.params.size() + lambda.optional_count) |
            std::views::reverse,
        nil_value(known_), [this](value tail, value const &head) {
            return store_.cons(head, std::move(tail));
        });
    return foundation::and_then(rest, [&](value const &list) {
        return bind_variable(
            state.env.variables, lambda.rest, list,
            std::ranges::contains(lambda.specials, lambda.rest));
    });
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::bind_next(k_params state)
    -> void {
    auto const &definition = program_.branch(state.node);
    auto const &lambda = std::get<core::core_lambda>(definition.tag);
    if (!state.tail_bound && state.next >= lambda.optional_count) {
        auto const checked = validate_keywords(lambda, state.args);
        if (!checked.has_value()) {
            signal_error(condition_type::program_error, nil_value(known_),
                         nil_value(known_), checked.error().message);
            return;
        }
        auto const scope = bind_argument_tail(state);
        if (!scope.has_value()) {
            complete(outcome{scope.error()});
            return;
        }
        state.env.variables = scope.value();
        state.tail_bound = true;
    }
    if (state.next < lambda.bindings.size()) {
        auto const &parameter = lambda.bindings[state.next];
        if (parameter.initializer < -1 ||
            parameter.initializer >= definition.children.size() - 1) {
            malformed();
            return;
        }
        auto const supplied = parameter_argument(state, parameter);
        if (!push(frame{state})) {
            return;
        }
        if (supplied) {
            complete(outcome{*supplied});
        } else if (parameter.initializer >= 0) {
            go_to(definition.children[parameter.initializer], state.env);
        } else {
            complete(outcome{nil_value(known_)});
        }
        return;
    }
    go_to(definition.children[definition.children.size() - 1], state.env);
}
// 1823f249-cc21-4e8d-b9f3-6da0c78da9e2 end
// 485a81ed-5f4c-43a1-9d7a-b29e8ec4a95b end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::bind_parameters(
    foundation::static_vector<symbol::symbol_id, core::max_lambda_params> const
        &params,
    arg_list const &args, value env, core::core_lambda const &lambda)
    -> foundation::result<value> {
    return foundation::fold_left_short(
        std::views::zip(params, args), std::move(env),
        [this, &lambda](value scope, auto const &binding) {
            auto const &[name, bound] = binding;
            return bind_variable(scope, name, bound,
                                 std::ranges::contains(lambda.specials, name));
        });
}

// ebf5ab4f-2564-4243-8b06-4fdeba63e416
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::bind_variable(
    value env, symbol::symbol_id name, value bound, bool special)
    -> foundation::result<value> {
    if (!special) {
        return environment::extend(store_, env, name, bound);
    }
    if (!push(frame{detail::k_dynamic{name, symbols_.value(name)}})) {
        return foundation::parse_error{{}, "control stack overflow"};
    }
    symbols_.set_value(name, std::move(bound));
    return env;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::restore_dynamic(
    detail::k_dynamic const &binding) -> void {
    if (binding.previous) {
        symbols_.set_value(binding.name, *binding.previous);
    } else {
        symbols_.clear_value(binding.name);
    }
}

// 0d661282-8d5b-413d-83c1-97334c0f29fa
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::begin_signal(
    value condition, detail::signal_kind kind, char const *message) -> void {
    int const cluster = handlers_;
    value const rest =
        cluster >= 0 ? std::get<detail::k_handlers>(konts_[cluster]).cluster
                     : nil_value(known_);
    if (push(frame{detail::k_signal{std::move(condition), kind, message,
                                    cluster, rest, handlers_}})) {
        // Resuming the frame with any value tries the first handler.
        complete(outcome{nil_value(known_)});
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::next_handler(detail::k_signal &f)
    -> void {
    if (auto const pair = as_cons(f.rest); pair.valid()) {
        // establish_handlers checked the cluster: it alternates type names
        // and handlers, and ends in nil.
        cons_cell const named = store_.cell(pair);
        cons_cell const handler = store_.cell(as_cons(named.cdr));
        f.rest = handler.cdr;
        auto const type = condition_type_of(named.car, symbols_);
        if (type &&
            is_subtype(std::get<value_condition>(f.condition).type, *type)) {
            handlers_ = std::get<detail::k_handlers>(konts_[f.cluster]).outer;
            arg_list args;
            args.push_back(f.condition);
            call_designator(handler.car, std::move(args));
        }
        return;
    }
    if (f.cluster >= 0) {
        f.cluster = std::get<detail::k_handlers>(konts_[f.cluster]).outer;
        f.rest = f.cluster >= 0
                     ? std::get<detail::k_handlers>(konts_[f.cluster]).cluster
                     : nil_value(known_);
        return;
    }
    detail::signal_kind const kind = f.kind;
    char const *const message = f.message;
    int const saved = f.saved;
    konts_.pop_back();
    handlers_ = saved;
    if (kind == detail::signal_kind::error) {
        complete(outcome{foundation::parse_error{{}, message}});
        return;
    }
    complete(outcome{nil_value(known_)});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::establish_handlers(arg_list const &args)
    -> void {
    struct walk {
        int count;
        value rest;
    };
    auto const walked = foundation::fold_left_short(
        store_.list(args[0]), walk{0, args[0]},
        [this](walk state, value const &element) -> foundation::result<walk> {
            if (state.count % 2 == 0 && !condition_type_of(element, symbols_)) {
                return foundation::parse_error{
                    {}, "handler-bind: not a condition type"};
            }
            ++state.count;
            state.rest = store_.cell(as_cons(state.rest)).cdr;
            return state;
        });
    if (!walked.has_value()) {
        complete(outcome{walked.error()});
        return;
    }
    if (walked.value().count % 2 != 0 ||
        !is_false(walked.value().rest, known_)) {
        complete(outcome{foundation::parse_error{
            {}, "handler-bind: malformed handler cluster"}});
        return;
    }
    if (!push(frame{detail::k_handlers{args[0], handlers_}})) {
        return;
    }
    handlers_ = konts_.size() - 1;
    call_designator(args[1], arg_list{});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::raise(builtin_op op,
                                              arg_list const &args) -> void {
    condition_type const simple =
        op == builtin_op::signal ? condition_type::simple_condition
        : op == builtin_op::warn ? condition_type::simple_warning
                                 : condition_type::simple_error;
    auto const made = coerce_condition(store_, args, simple, known_, symbols_);
    if (!made.has_value()) {
        complete(outcome{made.error()});
        return;
    }
    detail::signal_kind const kind =
        op == builtin_op::signal ? detail::signal_kind::signal
        : op == builtin_op::warn ? detail::signal_kind::warn
                                 : detail::signal_kind::error;
    if (op == builtin_op::warn && !establish_exit_restart("MUFFLE-WARNING")) {
        return;
    }
    auto const type = std::get<value_condition>(made.value()).type;
    begin_signal(made.value(), kind,
                 condition_types[static_cast<int>(type)].unhandled);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::signal_error(
    condition_type type, value first, value second, char const *message)
    -> void {
    auto const made = make_condition_object(store_, type, std::move(first),
                                            std::move(second));
    if (!made.has_value()) {
        // No room for the condition: the error still leaves, unsignaled.
        complete(outcome{foundation::parse_error{{}, message}});
        return;
    }
    begin_signal(made.value(), detail::signal_kind::error, message);
}

// 79ad3abc-f720-4987-8106-9ac17ff2a382
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::signal_arithmetic_error(
    condition_type type, builtin_op op, arg_list const &args,
    char const *message) -> void {
    // The operation is the symbol that names the builtin, which installing
    // the builtins interned. The operands are a fresh list of the arguments;
    // with no room for it, the slot holds nil and the error is still
    // signaled.
    auto const named = symbols_.find(row_of(op).name);
    auto const operands = foundation::fold_left_short(
        args | std::views::reverse, nil_value(known_),
        [this](value tail, value const &head) {
            return store_.cons(head, std::move(tail));
        });
    signal_error(type, named ? symbol_value(*named) : nil_value(known_),
                 operands.has_value() ? operands.value() : nil_value(known_),
                 message);
}
// 79ad3abc-f720-4987-8106-9ac17ff2a382 end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::signal_type_error(
    value datum, std::string_view expected, char const *message) -> void {
    // The expected type is interned here, when it is first needed; with no
    // room to intern it, the slot holds nil and the error is still signaled.
    auto const named = symbol::intern_checked(symbols_, expected);
    signal_error(condition_type::type_error, std::move(datum),
                 named.has_value() ? symbol_value(named.value())
                                   : nil_value(known_),
                 message);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::fail_designator(
    value const &designator, foundation::parse_error const &why) -> void {
    if (std::holds_alternative<value_symbol>(designator)) {
        signal_error(condition_type::undefined_function, designator,
                     nil_value(known_), why.message);
        return;
    }
    signal_type_error(designator, "FUNCTION", why.message);
}
// 0d661282-8d5b-413d-83c1-97334c0f29fa end

// 2c79e906-b77e-4848-961f-1bbcb3e51faa
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::establish_restarts(arg_list const &args)
    -> void {
    // Each name must be a symbol. Each restart is one cell holding its name
    // and function, so the cluster is a list of restarts in binding order.
    struct building {
        int count;
        value name;
        value head;
        cons_ref tail;
    };
    auto const add = [this](building state, value const &function) {
        return foundation::and_then(
            store_.cons(state.name, function), [&](value const &restart) {
                return foundation::fmap(
                    [&](value const &link) {
                        if (state.tail.valid()) {
                            store_.set_cdr(state.tail, link);
                        } else {
                            state.head = link;
                        }
                        state.tail = as_cons(link);
                        return state;
                    },
                    store_.cons(value{value_restart{as_cons(restart)}},
                                nil_value(known_)));
            });
    };
    auto const built = foundation::fold_left_short(
        store_.list(args[0]),
        building{0, nil_value(known_), nil_value(known_), cons_ref{}},
        [&](building state,
            value const &element) -> foundation::result<building> {
            bool const is_name = state.count % 2 == 0;
            ++state.count;
            if (!is_name) {
                return add(state, element);
            }
            if (!std::holds_alternative<value_symbol>(element)) {
                return foundation::parse_error{
                    {}, "restart-bind: a restart name is a symbol"};
            }
            state.name = element;
            return state;
        });
    if (!built.has_value()) {
        complete(outcome{built.error()});
        return;
    }
    if (built.value().count % 2 != 0) {
        complete(outcome{foundation::parse_error{
            {}, "restart-bind: malformed restart cluster"}});
        return;
    }
    if (push(frame{detail::k_restarts{built.value().head, -1}})) {
        call_designator(args[1], arg_list{});
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::establish_exit_restart(
    std::string_view name) -> bool {
    int const activation = next_activation_++;
    auto const named = symbol::intern_checked(symbols_, name);
    auto const cluster = foundation::and_then(named, [&](symbol::symbol_id id) {
        return foundation::and_then(
            store_.cons(symbol_value(id), value{value_fixnum{activation}}),
            [&](value const &cell) {
                return store_.cons(value{value_restart{as_cons(cell)}},
                                   nil_value(known_));
            });
    });
    if (!cluster.has_value()) {
        complete(outcome{cluster.error()});
        return false;
    }
    return push(frame{detail::k_restarts{cluster.value(), activation}});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::find_restart(
    value const &identifier) const -> std::optional<value> {
    auto const *wanted = std::get_if<value_restart>(&identifier);
    bool const by_name = std::holds_alternative<value_symbol>(identifier) &&
                         !is_false(identifier, known_);
    auto const matches = [&](value const &restart) {
        if (wanted != nullptr) {
            return restart == identifier;
        }
        return by_name &&
               store_.cell(std::get<value_restart>(restart).cell).car ==
                   identifier;
    };
    return std::ranges::fold_left(
        konts_ | std::views::reverse, std::optional<value>{},
        [&](std::optional<value> found, frame const &f) {
            auto const *cluster = std::get_if<detail::k_restarts>(&f);
            if (found || cluster == nullptr) {
                return found;
            }
            auto const restarts = store_.list(cluster->cluster);
            auto const at = std::ranges::find_if(restarts, matches);
            return at == restarts.end() ? std::nullopt
                                        : std::optional<value>{*at};
        });
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::compute_restarts()
    -> foundation::result<value> {
    struct building {
        value head;
        cons_ref tail;
    };
    auto const append =
        [this](building state,
               value const &restart) -> foundation::result<building> {
        return foundation::fmap(
            [this, state](value const &link) mutable {
                if (state.tail.valid()) {
                    store_.set_cdr(state.tail, link);
                } else {
                    state.head = link;
                }
                state.tail = as_cons(link);
                return state;
            },
            store_.cons(restart, nil_value(known_)));
    };
    auto const built = foundation::fold_left_short(
        konts_ | std::views::reverse, building{nil_value(known_), cons_ref{}},
        [&](building state, frame const &f) -> foundation::result<building> {
            auto const *cluster = std::get_if<detail::k_restarts>(&f);
            if (cluster == nullptr) {
                return state;
            }
            return foundation::fold_left_short(store_.list(cluster->cluster),
                                               state, append);
        });
    return foundation::fmap([](building const &state) { return state.head; },
                            built);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::invoke_restart(arg_list const &args)
    -> void {
    auto const found = find_restart(args[0]);
    if (!found) {
        signal_error(condition_type::control_error, nil_value(known_),
                     nil_value(known_), "invoke-restart: no such restart");
        return;
    }
    value const action = store_.cell(std::get<value_restart>(*found).cell).cdr;
    if (auto const *exit = std::get_if<value_fixnum>(&action)) {
        complete(outcome{unwind{{},
                                multiple_values{nil_value(known_)},
                                static_cast<int>(exit->value)}});
        return;
    }
    arg_list rest;
    rest.append_range(args | std::views::drop(1));
    call_designator(action, std::move(rest));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::standard_restart(
    builtin_op op, arg_list const &args) -> void {
    std::string_view const name =
        op == builtin_op::abort            ? "ABORT"
        : op == builtin_op::continue_      ? "CONTINUE"
        : op == builtin_op::muffle_warning ? "MUFFLE-WARNING"
        : op == builtin_op::store_value    ? "STORE-VALUE"
                                           : "USE-VALUE";
    bool const required =
        op == builtin_op::abort || op == builtin_op::muffle_warning;
    bool const takes_value =
        op == builtin_op::store_value || op == builtin_op::use_value;
    auto const id = symbols_.find(name);
    auto const found =
        id ? find_restart(symbol_value(*id)) : std::optional<value>{};
    if (!found) {
        if (required) {
            signal_error(condition_type::control_error, nil_value(known_),
                         nil_value(known_), "no such restart is active");
            return;
        }
        complete(outcome{nil_value(known_)});
        return;
    }
    arg_list invocation;
    invocation.push_back(*found);
    if (takes_value) {
        invocation.push_back(args[0]);
    }
    invoke_restart(invocation);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::continuable_error(arg_list const &args)
    -> void {
    arg_list designator;
    designator.append_range(args | std::views::drop(1));
    auto const made = coerce_condition(
        store_, designator, condition_type::simple_error, known_, symbols_);
    if (!made.has_value()) {
        complete(outcome{made.error()});
        return;
    }
    if (!establish_exit_restart("CONTINUE")) {
        return;
    }
    auto const type = std::get<value_condition>(made.value()).type;
    begin_signal(made.value(), detail::signal_kind::error,
                 condition_types[static_cast<int>(type)].unhandled);
}
// 2c79e906-b77e-4848-961f-1bbcb3e51faa end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::no_frames()
    -> frame_stack {
    if constexpr (Limits.grows) {
        return frame_stack(first_frames);
    } else {
        return frame_stack{};
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::run(int root)
    -> outcome {
    control_ = root;
    handlers_ = -1;
    env_ = detail::lexical_scope{nil_value(known_), nil_value(known_)};
    konts_ = no_frames();
    call_.reset();
    pending_ = outcome{nil_value(known_)};
    return drive();
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::call(
    function_binding target, std::span<value const> args) -> outcome {
    control_ = -1;
    handlers_ = -1;
    env_ = detail::lexical_scope{nil_value(known_), nil_value(known_)};
    konts_ = no_frames();
    call_.reset();
    pending_ = outcome{nil_value(known_)};
    auto const collected = collect_arguments(args);
    if (!collected.has_value()) {
        return outcome{collected.error()};
    }
    schedule_call(std::move(target), collected.value());
    return drive();
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::drive() -> outcome {
    auto const steps = foundation::trampoline(
        *this, Limits.steps, [](machine &m) { return m.step(); });
    // A budget failure halts before pending continuations can restore bindings.
    // Restore those frames from the inside out without running more Lisp code.
    if (!steps.has_value()) {
        std::ranges::for_each(
            konts_ | std::views::reverse, [this](frame const &f) {
                if (auto const *binding = std::get_if<detail::k_dynamic>(&f)) {
                    restore_dynamic(*binding);
                }
            });
        konts_ = no_frames();
        call_.reset();
        handlers_ = -1;
    }
    // The trampoline's success value is a step count, which says only that
    // the machine halted; what the program produced is in pending_.
    // Substituting one for the other is a map over the effect, and widening
    // the surviving error channel into outcome's is to_outcome's job —
    // spelling that widening out here made a second copy of it.
    return to_outcome(
        foundation::fmap([this](int) { return pending_; }, steps));
}

// ebf5ab4f-2564-4243-8b06-4fdeba63e416 end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::run() -> outcome {
    return run(program_.root());
}

// 58150ba5-295f-4242-88c5-40eab9ac3fa4
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::compare_next(detail::k_equal &f)
    -> void {
    cons_ref const left = as_cons(f.left);
    cons_ref const right = as_cons(f.right);
    // Identical objects are EQUAL without looking inside them.
    if (left.valid() && right.valid() && f.left != f.right) {
        cons_cell const a = store_.cell(left);
        cons_cell const b = store_.cell(right);
        f.left = a.cdr;
        f.right = b.cdr;
        if (push(frame{detail::k_equal{a.car, b.car, f.lenient}})) {
            complete(outcome{boolean_value(true, known_)});
        }
        return;
    }
    if (f.lenient) {
        compare_leniently(f);
        return;
    }
    auto const *left_text = std::get_if<value_string>(&f.left);
    auto const *right_text = std::get_if<value_string>(&f.right);
    bool const same =
        f.left == f.right ||
        (left_text != nullptr && right_text != nullptr &&
         store_.string(left_text->ref) == store_.string(right_text->ref));
    konts_.pop_back();
    complete(outcome{boolean_value(same, known_)});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::compare_leniently(detail::k_equal &f)
    -> void {
    auto const finish = [this](bool same) {
        konts_.pop_back();
        complete(outcome{boolean_value(same, known_)});
    };
    if (f.left == f.right) {
        finish(true);
        return;
    }
    auto const *left_text = std::get_if<value_string>(&f.left);
    auto const *right_text = std::get_if<value_string>(&f.right);
    if (detail::is_vector(f.left) && detail::is_vector(f.right)) {
        if (detail::sequence_length(store_, f.left) !=
            detail::sequence_length(store_, f.right)) {
            finish(false);
            return;
        }
        if (left_text != nullptr && right_text != nullptr) {
            finish(std::ranges::equal(store_.string(left_text->ref),
                                      store_.string(right_text->ref), {},
                                      upcase, upcase));
            return;
        }
        // A string and a vector compare element by element: the frame goes
        // on with a list of each one's elements in place of the arrays.
        arg_list both;
        both.push_back(f.left);
        both.push_back(f.right);
        auto const spelled = spell_sequences(both, 0, 2);
        if (!spelled.has_value()) {
            konts_.pop_back();
            complete(outcome{spelled.error()});
            return;
        }
        f.left = spelled.value()[0];
        f.right = spelled.value()[1];
        complete(outcome{boolean_value(true, known_)});
        return;
    }
    auto const *left_char = std::get_if<value_character>(&f.left);
    auto const *right_char = std::get_if<value_character>(&f.right);
    if (left_char != nullptr && right_char != nullptr) {
        finish(upcase(left_char->value) == upcase(right_char->value));
        return;
    }
    if (detail::is_real(f.left) && detail::is_real(f.right)) {
        arg_list both;
        both.push_back(f.left);
        both.push_back(f.right);
        auto const compared =
            apply_builtin(builtin_op::numeric_equal, both, store_, known_);
        finish(compared.is_value() && !is_false(compared.as_value(), known_));
        return;
    }
    finish(false);
}

namespace detail {

/// The keywords the list operations accept, in @ref walk_keys order.
inline constexpr std::array<std::string_view, 8> walk_keyword_names{
    ":TEST", ":TEST-NOT", ":KEY",           ":START",
    ":END",  ":FROM-END", ":INITIAL-VALUE", ":COUNT"};

/// Indexes into @ref walk_keyword_names.
enum walk_keyword : unsigned char {
    test_keyword,
    test_not_keyword,
    key_keyword,
    start_keyword,
    end_keyword,
    from_end_keyword,
    initial_value_keyword,
    count_keyword
};

/// The operation whose behaviour @p op shares: MEMBER for MEMBER-IF and
/// MEMBER-IF-NOT, REMOVE for DELETE and the -IF forms of both, and so on.
[[nodiscard]] constexpr auto walk_base(builtin_op op) -> builtin_op {
    switch (op) {
    case builtin_op::member_if:
    case builtin_op::member_if_not:
        return builtin_op::member;
    case builtin_op::assoc_if:
    case builtin_op::assoc_if_not:
        return builtin_op::assoc;
    case builtin_op::rassoc_if:
    case builtin_op::rassoc_if_not:
        return builtin_op::rassoc;
    case builtin_op::find_if:
    case builtin_op::find_if_not:
        return builtin_op::find;
    case builtin_op::position_if:
    case builtin_op::position_if_not:
        return builtin_op::position;
    case builtin_op::count_if:
    case builtin_op::count_if_not:
        return builtin_op::count;
    case builtin_op::remove_if:
    case builtin_op::remove_if_not:
    case builtin_op::delete_:
    case builtin_op::delete_if:
    case builtin_op::delete_if_not:
        return builtin_op::remove;
    default:
        return op;
    }
}

/// Returns true if @p op is an -IF-NOT form, which acts on the elements
/// its predicate rejects.
[[nodiscard]] constexpr auto negates(builtin_op op) -> bool {
    switch (op) {
    case builtin_op::member_if_not:
    case builtin_op::assoc_if_not:
    case builtin_op::rassoc_if_not:
    case builtin_op::find_if_not:
    case builtin_op::position_if_not:
    case builtin_op::count_if_not:
    case builtin_op::remove_if_not:
    case builtin_op::delete_if_not:
        return true;
    default:
        return false;
    }
}

/// Returns the keywords @p op accepts, one bit per @ref walk_keyword.
[[nodiscard]] constexpr auto walk_keywords_of(builtin_op op) -> unsigned {
    constexpr unsigned test = (1U << test_keyword) | (1U << test_not_keyword);
    constexpr unsigned key = 1U << key_keyword;
    constexpr unsigned bounds =
        (1U << start_keyword) | (1U << end_keyword) | (1U << from_end_keyword);
    constexpr unsigned count = 1U << count_keyword;
    switch (op) {
    case builtin_op::member:
    case builtin_op::assoc:
    case builtin_op::rassoc:
    case builtin_op::union_:
    case builtin_op::intersection:
    case builtin_op::set_difference:
    case builtin_op::subsetp:
    case builtin_op::adjoin:
    case builtin_op::subst:
        return test | key;
    case builtin_op::member_if:
    case builtin_op::member_if_not:
    case builtin_op::assoc_if:
    case builtin_op::assoc_if_not:
    case builtin_op::rassoc_if:
    case builtin_op::rassoc_if_not:
    case builtin_op::sort:
    case builtin_op::stable_sort:
        return key;
    case builtin_op::find:
    case builtin_op::position:
    case builtin_op::count:
        return test | key | bounds;
    case builtin_op::remove:
    case builtin_op::delete_:
        return test | key | bounds | count;
    case builtin_op::remove_if:
    case builtin_op::remove_if_not:
    case builtin_op::delete_if:
    case builtin_op::delete_if_not:
        return key | bounds | count;
    case builtin_op::reduce:
        return key | bounds | (1U << initial_value_keyword);
    default:
        return key | bounds;
    }
}

/// Returns true if @p op looks for an item, rather than testing each
/// element with a predicate.
[[nodiscard]] constexpr auto seeks_item(builtin_op op) -> bool {
    return (walk_keywords_of(op) & (1U << test_keyword)) != 0;
}

/// Returns true if @p op gathers the elements it keeps.
[[nodiscard]] constexpr auto removes(builtin_op op) -> bool {
    return walk_base(op) == builtin_op::remove;
}

/// Returns true if @p op counts the elements that match.
[[nodiscard]] constexpr auto counts(builtin_op op) -> bool {
    return walk_base(op) == builtin_op::count;
}

} // namespace detail

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::read_walk_keys(
    builtin_op op, arg_list const &args, int first) const
    -> std::optional<walk_keys> {
    return read_keys(args, first, detail::walk_keyword_names,
                     detail::walk_keywords_of(op));
}

template <limits Limits, class CoreTree, class SymbolTable>
template <std::size_t N>
constexpr auto machine<Limits, CoreTree, SymbolTable>::read_keys(
    arg_list const &args, int first,
    std::array<std::string_view, N> const &names, unsigned accepted) const
    -> std::optional<std::array<std::optional<value>, N>> {
    if ((args.size() - first) % 2 != 0) {
        return std::nullopt;
    }
    struct reading {
        std::array<std::optional<value>, N> keys;
        bool unknown;
        bool allow_other;
    };
    auto const read = std::ranges::fold_left(
        args | std::views::drop(first) | std::views::chunk(2),
        reading{{}, false, false}, [&](reading state, auto const &pair) {
            value const &name = *pair.begin();
            value const &argument = *std::next(pair.begin());
            auto const *symbol = std::get_if<value_symbol>(&name);
            std::string_view const spelled =
                symbol != nullptr ? symbols_.name(symbol->id) : "";
            if (spelled == ":ALLOW-OTHER-KEYS") {
                state.allow_other =
                    state.allow_other || !is_false(argument, known_);
                return state;
            }
            auto const found = std::ranges::find(names, spelled);
            auto const which = static_cast<int>(found - names.begin());
            if (found == names.end() || (accepted & (1U << which)) == 0) {
                state.unknown = true;
                return state;
            }
            if (!state.keys[which]) {
                state.keys[which] = argument;
            }
            return state;
        });
    if (read.unknown && !read.allow_other) {
        return std::nullopt;
    }
    return read.keys;
}

template <limits Limits, class CoreTree, class SymbolTable>
template <class Lists>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::all_proper(Lists const &lists,
                                                   bool sequences_too) -> bool {
    auto const improper =
        std::ranges::find_if(lists, [this, sequences_too](value const &list) {
            if (sequences_too && detail::is_vector(list)) {
                return false;
            }
            return (!is_false(list, known_) && !detail::is_cons(list)) ||
                   !is_false(detail::list_end(store_, list).tail, known_);
        });
    if (improper == std::ranges::end(lists)) {
        return true;
    }
    if (sequences_too && !detail::is_cons(*improper)) {
        signal_type_error(*improper, "SEQUENCE", "argument must be a sequence");
    } else {
        signal_type_error(*improper, "LIST", "argument must be a proper list");
    }
    return false;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::choose_test(walk_keys const &given)
    -> std::optional<std::pair<value, bool>> {
    if (given[detail::test_keyword] && given[detail::test_not_keyword]) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "both :test and :test-not given");
        return std::nullopt;
    }
    bool const negate = given[detail::test_not_keyword].has_value();
    return std::pair{
        given[detail::test_not_keyword].value_or(
            given[detail::test_keyword].value_or(
                value{value_function{function_binding{builtin_op::eql}}})),
        negate};
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::begin_walk(
    builtin_op op, arg_list const &passed) -> void {
    if (op == builtin_op::sort || op == builtin_op::stable_sort) {
        begin_sort(passed);
        return;
    }
    if (compares_sets(op)) {
        begin_set(op, passed);
        return;
    }
    if (op == builtin_op::subst) {
        begin_subst(passed);
        return;
    }
    if (op == builtin_op::search || op == builtin_op::mismatch) {
        begin_match(op, passed);
        return;
    }
    bool const maps = maps_lists(op);
    int const sequences = maps ? passed.size() - 1 : 1;
    if (!all_proper(passed | std::views::drop(1) | std::views::take(sequences),
                    takes_sequences(op))) {
        return;
    }
    // A string or vector is walked as a fresh list of its elements.
    auto const spelled = spell_sequences(passed, 1, sequences);
    if (!spelled.has_value()) {
        complete(outcome{spelled.error()});
        return;
    }
    arg_list const &args = spelled.value();
    auto const lists = args | std::views::drop(1) | std::views::take(sequences);
    if (maps) {
        auto const cursors =
            detail::build_list(store_, lists, nil_value(known_), known_);
        if (!cursors.has_value()) {
            complete(outcome{cursors.error()});
            return;
        }
        detail::k_walk f{};
        f.op = op;
        f.function = args[0];
        f.item = args[1];
        f.rest = cursors.value();
        f.result = nil_value(known_);
        if (push(frame{std::move(f)})) {
            walk_next(std::get<detail::k_walk>(konts_[konts_.size() - 1]));
        }
        return;
    }
    auto const keys = read_walk_keys(op, args, 2);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    auto const &given = *keys;
    auto const test = choose_test(given);
    if (!test) {
        return;
    }
    value const list = args[1];
    int const length = detail::list_end(store_, list).cells;
    value const nil = nil_value(known_);
    value const start_given =
        given[detail::start_keyword].value_or(value{value_fixnum{0}});
    value const end_given = given[detail::end_keyword].value_or(nil);
    auto const start = detail::as_index(start_given);
    auto const end = is_false(end_given, known_) ? std::optional<int>{length}
                                                 : detail::as_index(end_given);
    if (!start || *start > length) {
        signal_type_error(start_given, "INTEGER",
                          "bounding index out of range");
        return;
    }
    if (!end || *end > length || *end < *start) {
        signal_type_error(end_given, "INTEGER", "bounding index out of range");
        return;
    }
    // A :count of nil removes every match, and a negative one removes none.
    value const count_given = given[detail::count_keyword].value_or(nil);
    auto const *count = std::get_if<value_fixnum>(&count_given);
    if (count == nullptr && !is_false(count_given, known_)) {
        signal_type_error(count_given, "INTEGER", "count must be an integer");
        return;
    }
    detail::k_walk f{};
    f.op = op;
    f.spells =
        detail::removes(op) && std::holds_alternative<value_string>(passed[1]);
    f.vectors =
        detail::removes(op) && std::holds_alternative<value_vector>(passed[1]);
    f.start = *start;
    f.end = *end;
    f.remaining = count != nullptr ? std::max(count->value, 0) : -1;
    f.key = given[detail::key_keyword].value_or(nil);
    f.result = detail::counts(op) ? value{value_fixnum{0}} : nil;
    if (detail::seeks_item(op)) {
        f.item = args[0];
        f.function = test->first;
        f.negate = test->second;
    } else {
        f.function = args[0];
        f.negate = detail::negates(op);
    }
    if (given[detail::initial_value_keyword]) {
        f.result = *given[detail::initial_value_keyword];
        f.seeded = true;
    }
    bool const from_end =
        !is_false(given[detail::from_end_keyword].value_or(nil), known_);
    // Removing a limited count from the end visits every element, last
    // first, and gathers the kept ones onto the front of the result.
    bool const removes_from_end =
        detail::removes(op) && from_end && f.remaining >= 0;
    if (detail::removes(op) && !removes_from_end) {
        // Every element is visited, and those outside the bounds are kept.
        f.rest = list;
    } else if (from_end && !detail::counts(op)) {
        // The elements, last first; positions count down. A walk that
        // removes visits them all, and any other walk the bounded ones.
        int const first = removes_from_end ? 0 : *start;
        int const past = removes_from_end ? length : *end;
        auto const reversed = foundation::fold_left_short(
            store_.list(detail::follow_cdrs(store_, list, first).tail) |
                std::views::take(past - first),
            nil, [this](value backwards, value const &element) {
                return store_.cons(element, std::move(backwards));
            });
        if (!reversed.has_value()) {
            complete(outcome{reversed.error()});
            return;
        }
        f.rest = reversed.value();
        f.backward = true;
        f.index = past - 1;
    } else {
        f.rest = detail::follow_cdrs(store_, list, *start).tail;
        f.index = *start;
    }
    if (push(frame{std::move(f)})) {
        walk_next(std::get<detail::k_walk>(konts_[konts_.size() - 1]));
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::walk_next(detail::k_walk &f) -> void {
    if (maps_lists(f.op) || f.op == builtin_op::map_into) {
        auto const tails = store_.list(f.rest);
        if (f.remaining == 0 || !std::ranges::all_of(tails, detail::is_cons)) {
            walk_finish(f);
            return;
        }
        bool const whole = f.op == builtin_op::maplist ||
                           f.op == builtin_op::mapl ||
                           f.op == builtin_op::mapcon;
        struct gathering {
            arg_list args;
            value cursor;
        };
        auto const gathered = std::ranges::fold_left(
            tails, gathering{{}, f.rest},
            [this, whole](gathering state, value const &tail) {
                cons_ref const cursor = as_cons(state.cursor);
                cons_cell const visited = store_.cell(as_cons(tail));
                state.args.push_back(whole ? tail : visited.car);
                store_.set_car(cursor, visited.cdr);
                state.cursor = store_.cell(cursor).cdr;
                return state;
            });
        f.stage = detail::walk_stage::call;
        call_designator(f.function, gathered.args);
        return;
    }
    bool const forward_bounded = !f.backward && !detail::removes(f.op);
    if (!detail::is_cons(f.rest) || (forward_bounded && f.index >= f.end)) {
        walk_finish(f);
        return;
    }
    cons_cell const visited = store_.cell(as_cons(f.rest));
    f.current = f.rest;
    f.element = visited.car;
    f.rest = visited.cdr;
    f.position = f.index;
    f.index += f.backward ? -1 : 1;
    f.stage = detail::walk_stage::advance;
    if (detail::removes(f.op) &&
        (f.position < f.start || f.position >= f.end || f.remaining == 0)) {
        if (walk_collect(f, f.element)) {
            complete(outcome{nil_value(known_)});
        }
        return;
    }
    value keyed = f.element;
    builtin_op const base = detail::walk_base(f.op);
    if (base == builtin_op::assoc || base == builtin_op::rassoc) {
        if (is_false(f.element, known_)) {
            complete(outcome{nil_value(known_)});
            return;
        }
        cons_ref const pair = as_cons(f.element);
        if (!pair.valid()) {
            signal_type_error(f.element, "LIST",
                              "alist element must be a cons");
            return;
        }
        keyed = base == builtin_op::assoc ? store_.cell(pair).car
                                          : store_.cell(pair).cdr;
    }
    if (!is_false(f.key, known_)) {
        f.stage = detail::walk_stage::key;
        arg_list args;
        args.push_back(keyed);
        call_designator(f.key, std::move(args));
        return;
    }
    walk_keyed(f, keyed);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::walk_keyed(detail::k_walk &f,
                                                   value const &keyed) -> void {
    arg_list args;
    if (f.op == builtin_op::reduce) {
        if (!f.seeded) {
            f.result = keyed;
            f.seeded = true;
            f.stage = detail::walk_stage::advance;
            complete(outcome{nil_value(known_)});
            return;
        }
        // From the end, each element is combined with what follows it.
        args.push_back(f.backward ? keyed : f.result);
        args.push_back(f.backward ? f.result : keyed);
        f.stage = detail::walk_stage::call;
    } else {
        if (detail::seeks_item(f.op)) {
            args.push_back(f.item);
        }
        args.push_back(keyed);
        f.stage = detail::walk_stage::test;
    }
    call_designator(f.function, std::move(args));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::walk_decide(detail::k_walk &f,
                                                    bool matched) -> void {
    switch (detail::walk_base(f.op)) {
    case builtin_op::find:
    case builtin_op::assoc:
    case builtin_op::rassoc:
        if (matched) {
            walk_return(f.element);
            return;
        }
        break;
    case builtin_op::member:
        if (matched) {
            walk_return(f.current);
            return;
        }
        break;
    case builtin_op::position:
        if (matched) {
            walk_return(value{value_fixnum{f.position}});
            return;
        }
        break;
    case builtin_op::count:
        if (matched) {
            f.result =
                value{value_fixnum{std::get<value_fixnum>(f.result).value + 1}};
        }
        break;
    default:
        // REMOVE and its relatives keep what does not match, and drop at
        // most the count of what does.
        if (matched && f.remaining > 0) {
            --f.remaining;
        }
        if (!matched && !walk_collect(f, f.element)) {
            return;
        }
        break;
    }
    walk_next(f);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::walk_called(
    detail::k_walk &f, value const &answer) -> void {
    bool const holds = !is_false(answer, known_);
    switch (f.op) {
    case builtin_op::reduce:
        f.result = answer;
        break;
    case builtin_op::mapcar:
    case builtin_op::maplist:
        if (!walk_collect(f, answer)) {
            return;
        }
        break;
    case builtin_op::mapcan:
    case builtin_op::mapcon:
        if (!walk_join(f, answer)) {
            return;
        }
        break;
    case builtin_op::map_into:
        if (!store_mapped(f, answer)) {
            return;
        }
        break;
    case builtin_op::some:
        if (holds) {
            walk_return(answer);
            return;
        }
        break;
    case builtin_op::every:
    case builtin_op::notany:
        if (holds == (f.op == builtin_op::notany)) {
            walk_return(nil_value(known_));
            return;
        }
        break;
    case builtin_op::notevery:
        if (!holds) {
            walk_return(boolean_value(true, known_));
            return;
        }
        break;
    default:
        break;
    }
    walk_next(f);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::walk_collect(detail::k_walk &f, value v)
    -> bool {
    if (!f.backward) {
        return gather(f.result, f.last, std::move(v));
    }
    auto const made = store_.cons(std::move(v), f.result);
    if (!made.has_value()) {
        complete(outcome{made.error()});
        return false;
    }
    f.result = made.value();
    return true;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::gather(value &head,
                                                              cons_ref &last,
                                                              value v) -> bool {
    auto const made = store_.cons(std::move(v), nil_value(known_));
    if (!made.has_value()) {
        complete(outcome{made.error()});
        return false;
    }
    if (last.valid()) {
        store_.set_cdr(last, made.value());
    } else {
        head = made.value();
    }
    last = as_cons(made.value());
    return true;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::walk_join(detail::k_walk &f,
                                                  value const &v) -> bool {
    if (is_false(v, known_)) {
        return true;
    }
    if (!detail::is_cons(v)) {
        signal_type_error(v, "LIST", "mapcan: a result must be a list");
        return false;
    }
    if (f.last.valid()) {
        store_.set_cdr(f.last, v);
    } else {
        f.result = v;
    }
    int const cells = detail::list_end(store_, v).cells;
    f.last = as_cons(detail::follow_cdrs(store_, v, cells - 1).tail);
    return true;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::walk_finish(detail::k_walk &f) -> void {
    switch (f.op) {
    case builtin_op::mapc:
    case builtin_op::mapl:
    case builtin_op::map_into:
        walk_return(f.item);
        return;
    case builtin_op::reduce:
        if (!f.seeded) {
            f.stage = detail::walk_stage::empty;
            call_designator(f.function, arg_list{});
            return;
        }
        walk_return(f.result);
        return;
    case builtin_op::mapcar:
        if (f.spells || f.vectors) {
            // MAP to a string or vector type: the gathered list is fresh.
            value const gathered = f.result;
            sequence_shape const shape =
                f.spells ? sequence_shape::string : sequence_shape::vector;
            konts_.pop_back();
            complete_shaped(shape, gathered, true);
            return;
        }
        walk_return(f.result);
        return;
    case builtin_op::mapcan:
    case builtin_op::maplist:
    case builtin_op::mapcon:
        walk_return(f.result);
        return;
    case builtin_op::every:
    case builtin_op::notany:
        walk_return(boolean_value(true, known_));
        return;
    default:
        if (f.spells) {
            auto const made = store_.make_string(
                store_.list(f.result) |
                std::views::transform([](value const &element) {
                    return std::get<value_character>(element).value;
                }));
            if (!made.has_value()) {
                complete(outcome{made.error()});
                return;
            }
            walk_return(made.value());
            return;
        }
        if (f.vectors) {
            // The walk kept elements of a fresh copy, so the vector can
            // take the list it gathered as its own.
            auto const made = store_.make_vector(f.result);
            if (!made.has_value()) {
                complete(outcome{made.error()});
                return;
            }
            walk_return(made.value());
            return;
        }
        walk_return(detail::removes(f.op) || detail::counts(f.op)
                        ? f.result
                        : nil_value(known_));
        return;
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::walk_return(value v)
    -> void {
    konts_.pop_back();
    complete(outcome{std::move(v)});
}
// 58150ba5-295f-4242-88c5-40eab9ac3fa4 end

// 1edb9e79-cf1d-4f78-ad0a-021aff061d9e
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::begin_sort(arg_list const &args)
    -> void {
    if (!all_proper(args | std::views::take(1), true)) {
        return;
    }
    auto const keys = read_walk_keys(builtin_op::sort, args, 2);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    int const length = detail::sequence_length(store_, args[0]);
    if (length < 2) {
        complete(outcome{args[0]});
        return;
    }
    bool const spelled_out = std::holds_alternative<value_string>(args[0]) ||
                             std::holds_alternative<value_vector>(args[0]);
    auto const spelled = spell_sequences(args, 0, 1);
    if (!spelled.has_value()) {
        complete(outcome{spelled.error()});
        return;
    }
    detail::k_sort f{};
    f.predicate = args[1];
    f.key = (*keys)[detail::key_keyword].value_or(nil_value(known_));
    f.pending = spelled.value()[0];
    f.merged = nil_value(known_);
    f.target = spelled_out ? args[0] : nil_value(known_);
    f.length = length;
    if (push(frame{std::move(f)})) {
        sort_next(std::get<detail::k_sort>(konts_[konts_.size() - 1]));
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::sort_next(detail::k_sort &f) -> void {
    // Appends the run @p run, which ends in nil, to the pass's output.
    auto const append_run = [this, &f](value const &run) {
        if (f.last.valid()) {
            store_.set_cdr(f.last, run);
        } else {
            f.merged = run;
        }
        if (detail::is_cons(run)) {
            f.last = detail::last_cell(store_, run);
        }
    };
    // Cuts the first @c width cells off the pending cells.
    auto const take_run = [this, &f]() {
        value const run = f.pending;
        value const end = detail::follow_cdrs(store_, run, f.width - 1).tail;
        if (!detail::is_cons(end)) {
            f.pending = nil_value(known_);
            return run;
        }
        f.pending = store_.cell(as_cons(end)).cdr;
        store_.set_cdr(as_cons(end), nil_value(known_));
        return run;
    };
    if (!detail::is_cons(f.pending)) {
        // A pass has ended, and its runs are twice as long.
        f.width *= 2;
        if (f.width >= f.length) {
            sort_finish(f);
            return;
        }
        f.pending = f.merged;
        f.merged = nil_value(known_);
        f.last = cons_ref{};
    }
    f.left = take_run();
    if (!detail::is_cons(f.pending)) {
        // A run with nothing to merge with ends the pass as it is. The
        // next pass's first merge has a right run, because its runs are
        // shorter than the list.
        append_run(f.left);
        sort_next(f);
        return;
    }
    f.right = take_run();
    sort_compare(f);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::sort_finish(detail::k_sort &f) -> void {
    if (auto const *text = std::get_if<value_string>(&f.target)) {
        std::ranges::transform(
            store_.list(f.merged), store_.characters(text->ref).begin(),
            [](value const &element) {
                return std::get<value_character>(element).value;
            });
        walk_return(f.target);
        return;
    }
    if (auto const *vector = std::get_if<value_vector>(&f.target)) {
        detail::store_elements(store_, store_.vector_contents(*vector),
                               store_.list(f.merged));
        walk_return(f.target);
        return;
    }
    walk_return(f.merged);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::sort_compare(detail::k_sort &f)
    -> void {
    value const right = store_.cell(as_cons(f.right)).car;
    arg_list args;
    if (!is_false(f.key, known_)) {
        f.stage = detail::sort_stage::right_key;
        args.push_back(right);
        call_designator(f.key, std::move(args));
        return;
    }
    f.stage = detail::sort_stage::test;
    args.push_back(right);
    args.push_back(store_.cell(as_cons(f.left)).car);
    call_designator(f.predicate, std::move(args));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::sort_answer(
    detail::k_sort &f, value const &answer) -> void {
    arg_list args;
    switch (f.stage) {
    case detail::sort_stage::right_key:
        f.right_key = answer;
        f.stage = detail::sort_stage::left_key;
        args.push_back(store_.cell(as_cons(f.left)).car);
        call_designator(f.key, std::move(args));
        return;
    case detail::sort_stage::left_key:
        f.stage = detail::sort_stage::test;
        args.push_back(f.right_key);
        args.push_back(answer);
        call_designator(f.predicate, std::move(args));
        return;
    case detail::sort_stage::test:
        break;
    }
    // The right element goes first only if it is strictly before the left,
    // so equal elements keep their order.
    bool const right_first = !is_false(answer, known_);
    value &run = right_first ? f.right : f.left;
    value const taken = run;
    run = store_.cell(as_cons(taken)).cdr;
    if (f.last.valid()) {
        store_.set_cdr(f.last, taken);
    } else {
        f.merged = taken;
    }
    f.last = as_cons(taken);
    if (detail::is_cons(f.left) && detail::is_cons(f.right)) {
        sort_compare(f);
        return;
    }
    value const rest = detail::is_cons(f.left) ? f.left : f.right;
    store_.set_cdr(f.last, rest);
    if (detail::is_cons(rest)) {
        f.last = detail::last_cell(store_, rest);
    }
    sort_next(f);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::begin_set(
    builtin_op op, arg_list const &args) -> void {
    bool const adjoins = op == builtin_op::adjoin;
    if (!all_proper(args | std::views::drop(adjoins ? 1 : 0) |
                    std::views::take(adjoins ? 1 : 2))) {
        return;
    }
    auto const keys = read_walk_keys(op, args, 2);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    auto const test = choose_test(*keys);
    if (!test) {
        return;
    }
    value rest = args[0];
    if (adjoins) {
        auto const made = store_.cons(args[0], nil_value(known_));
        if (!made.has_value()) {
            complete(outcome{made.error()});
            return;
        }
        rest = made.value();
    }
    detail::k_set f{};
    f.op = op;
    f.test = test->first;
    f.negate = test->second;
    f.key = (*keys)[detail::key_keyword].value_or(nil_value(known_));
    f.rest = rest;
    f.other = args[1];
    // UNION gathers onto the front of the second list.
    f.result = op == builtin_op::union_ ? args[1] : nil_value(known_);
    if (push(frame{std::move(f)})) {
        set_next(std::get<detail::k_set>(konts_[konts_.size() - 1]));
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::set_next(detail::k_set &f) -> void {
    if (!detail::is_cons(f.rest)) {
        walk_return(f.op == builtin_op::subsetp ? boolean_value(true, known_)
                                                : f.result);
        return;
    }
    cons_cell const visited = store_.cell(as_cons(f.rest));
    f.element = visited.car;
    f.rest = visited.cdr;
    if (!is_false(f.key, known_)) {
        f.stage = detail::set_stage::key;
        arg_list args;
        args.push_back(f.element);
        call_designator(f.key, std::move(args));
        return;
    }
    set_member(f, f.element);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::set_member(detail::k_set &f,
                                                   value const &keyed) -> void {
    f.stage = detail::set_stage::member;
    detail::k_walk member{};
    member.op = builtin_op::member;
    member.function = f.test;
    member.negate = f.negate;
    member.key = f.key;
    member.item = keyed;
    member.rest = f.other;
    member.result = nil_value(known_);
    member.end = std::numeric_limits<int>::max();
    if (push(frame{std::move(member)})) {
        walk_next(std::get<detail::k_walk>(konts_[konts_.size() - 1]));
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::set_decide(detail::k_set &f, bool found)
    -> void {
    switch (f.op) {
    case builtin_op::union_: {
        if (found) {
            break;
        }
        auto const made = store_.cons(f.element, f.result);
        if (!made.has_value()) {
            complete(outcome{made.error()});
            return;
        }
        f.result = made.value();
        break;
    }
    case builtin_op::intersection:
    case builtin_op::set_difference:
        if (found == (f.op == builtin_op::intersection) &&
            !gather(f.result, f.last, f.element)) {
            return;
        }
        break;
    case builtin_op::subsetp:
        if (!found) {
            walk_return(nil_value(known_));
            return;
        }
        break;
    default: {
        // ADJOIN: the list itself, or the item on its front.
        if (found) {
            walk_return(f.other);
            return;
        }
        auto const made = store_.cons(f.element, f.other);
        if (!made.has_value()) {
            complete(outcome{made.error()});
            return;
        }
        walk_return(made.value());
        return;
    }
    }
    set_next(f);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::begin_subst(arg_list const &args)
    -> void {
    auto const keys = read_walk_keys(builtin_op::subst, args, 3);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    auto const test = choose_test(*keys);
    if (!test) {
        return;
    }
    detail::k_subst f{};
    f.replacement = args[0];
    f.item = args[1];
    f.test = test->first;
    f.negate = test->second;
    f.key = (*keys)[detail::key_keyword].value_or(nil_value(known_));
    f.pending = nil_value(known_);
    if (push(frame{std::move(f)})) {
        subst_examine(std::get<detail::k_subst>(konts_[konts_.size() - 1]),
                      args[2]);
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::subst_examine(
    detail::k_subst &f, value const &subtree) -> void {
    f.subtree = subtree;
    arg_list args;
    if (!is_false(f.key, known_)) {
        f.stage = detail::subst_stage::key;
        args.push_back(subtree);
        call_designator(f.key, std::move(args));
        return;
    }
    f.stage = detail::subst_stage::test;
    args.push_back(f.item);
    args.push_back(subtree);
    call_designator(f.test, std::move(args));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::subst_decide(detail::k_subst &f,
                                                     bool matched) -> void {
    value replaced = matched ? f.replacement : f.subtree;
    if (!matched && detail::is_cons(f.subtree)) {
        // A copy whose halves are the original's until they are looked at.
        cons_cell const original = store_.cell(as_cons(f.subtree));
        auto const copy = store_.cons(original.car, original.cdr);
        if (!copy.has_value()) {
            complete(outcome{copy.error()});
            return;
        }
        auto const waiting = store_.cons(copy.value(), f.pending);
        if (!waiting.has_value()) {
            complete(outcome{waiting.error()});
            return;
        }
        f.pending = waiting.value();
        replaced = copy.value();
    }
    if (!f.cell.valid()) {
        // The whole tree: a match or an atom is the answer.
        if (!detail::is_cons(replaced) || matched) {
            walk_return(replaced);
            return;
        }
        f.result = replaced;
    } else if (f.in_cdr) {
        store_.set_cdr(f.cell, replaced);
    } else {
        store_.set_car(f.cell, replaced);
    }
    subst_advance(f);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::subst_advance(detail::k_subst &f)
    -> void {
    if (f.cell.valid() && !f.in_cdr) {
        f.in_cdr = true;
        subst_examine(f, store_.cell(f.cell).cdr);
        return;
    }
    if (!detail::is_cons(f.pending)) {
        walk_return(f.result);
        return;
    }
    cons_cell const waiting = store_.cell(as_cons(f.pending));
    f.pending = waiting.cdr;
    f.cell = as_cons(waiting.car);
    f.in_cdr = false;
    subst_examine(f, store_.cell(f.cell).car);
}
// 1edb9e79-cf1d-4f78-ad0a-021aff061d9e end

// b2972979-fc8c-4837-aee0-b436a39fcfe4
namespace detail {

/// The keywords STRING= and its relatives accept, in order.
inline constexpr std::array<std::string_view, 4> compare_keyword_names{
    ":START1", ":END1", ":START2", ":END2"};

/// The keywords the case conversions accept, in order.
inline constexpr std::array<std::string_view, 2> bound_keyword_names{":START",
                                                                     ":END"};

/// The keywords WRITE accepts, in order; WRITE-TO-STRING accepts the
/// first three.
inline constexpr std::array<std::string_view, 4> write_keyword_names{
    ":ESCAPE", ":BASE", ":RADIX", ":STREAM"};

/// The keyword CLOSE accepts. A string output stream has nothing to
/// abort, so `:abort` changes nothing.
inline constexpr std::array<std::string_view, 1> close_keyword_names{":ABORT"};

/// The keywords MAKE-STRING accepts, in order. The element type is
/// accepted and not read: every string holds characters.
inline constexpr std::array<std::string_view, 2> make_string_keyword_names{
    ":INITIAL-ELEMENT", ":ELEMENT-TYPE"};

/// The keywords MAKE-ARRAY accepts. An element type would choose a
/// specialized array, which there is none of yet, so it is not one.
inline constexpr std::array<std::string_view, 2> make_array_keyword_names{
    ":INITIAL-ELEMENT", ":INITIAL-CONTENTS"};

} // namespace detail

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::designated_text(
    value const &designator) const -> std::optional<std::string_view> {
    if (auto const *text = std::get_if<value_string>(&designator)) {
        return store_.string(text->ref);
    }
    if (auto const *symbol = std::get_if<value_symbol>(&designator)) {
        return symbols_.name(symbol->id);
    }
    if (auto const *character = std::get_if<value_character>(&designator)) {
        return std::string_view{&character->value, 1};
    }
    return std::nullopt;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::read_bounds(
    std::optional<value> const &start_given,
    std::optional<value> const &end_given, int length)
    -> std::optional<std::pair<int, int>> {
    value const start_value = start_given.value_or(value{value_fixnum{0}});
    value const end_value = end_given.value_or(nil_value(known_));
    auto const start = detail::as_index(start_value);
    auto const end = is_false(end_value, known_) ? std::optional<int>{length}
                                                 : detail::as_index(end_value);
    if (!start || *start > length) {
        signal_type_error(start_value, "INTEGER",
                          "bounding index out of range");
        return std::nullopt;
    }
    if (!end || *end > length || *end < *start) {
        signal_type_error(end_value, "INTEGER", "bounding index out of range");
        return std::nullopt;
    }
    return std::pair{*start, *end};
}

// 3638f518-4aa1-4847-8552-e1b12840d6d6
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::current_style(bool escape)
    -> std::optional<print_style> {
    auto const value_of = [this](std::string_view name) {
        auto const id = symbols_.find(name);
        return id ? symbols_.value(*id) : std::nullopt;
    };
    print_style style{escape, 10, false};
    if (auto const base = value_of("*PRINT-BASE*")) {
        auto const *n = std::get_if<value_fixnum>(&*base);
        if (n == nullptr || n->value < 2 || n->value > 36) {
            signal_type_error(*base, "(INTEGER 2 36)",
                              "*print-base* must be an integer from 2 to 36");
            return std::nullopt;
        }
        style.base = n->value;
    }
    if (auto const radix = value_of("*PRINT-RADIX*")) {
        style.radix = !is_false(*radix, known_);
    }
    return style;
}

// 6fa39bec-06ce-4ea5-8226-863a84a1dd4c
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::coerce(arg_list const &args) -> void {
    auto const &object = args[0];
    auto const &type = args[1];
    if (names_standard(type, "T", symbols_)) {
        complete(outcome{object});
        return;
    }
    if (auto const format = coerce_format(object, type, symbols_)) {
        if (!detail::is_real(object)) {
            signal_error(condition_type::type_error, object, type,
                         "coerce: argument must be a real");
            return;
        }
        auto const converted =
            detail::to_float(detail::real_of(object, store_), *format);
        if (!converted) {
            signal_arithmetic_error(condition_type::floating_point_overflow,
                                    builtin_op::coerce, args,
                                    "floating-point overflow");
            return;
        }
        complete(outcome{detail::float_value(*converted)});
        return;
    }
    if (auto const holds = numeric_typep(object, type, symbols_)) {
        if (*holds) {
            complete(outcome{object});
            return;
        }
        signal_error(condition_type::type_error, object, type,
                     "coerce: argument is not of the type");
        return;
    }
    if (auto const holds = object_typep(object, type, known_, symbols_)) {
        if (*holds) {
            // CLHS: an object already of the type is returned itself.
            complete(outcome{object});
            return;
        }
        coerce_to_sequence(object, type);
        return;
    }
    complete(outcome{
        foundation::parse_error{{}, "coerce to this type is not implemented"}});
}
// 6fa39bec-06ce-4ea5-8226-863a84a1dd4c end

// db64c13b-6c34-41f8-851d-2959b9ff7ece
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::coerce_to_sequence(
    value const &object, value const &type) -> void {
    if (names_standard(type, "CHARACTER", symbols_)) {
        // A string designator of one character designates that character.
        auto const *text = std::get_if<value_string>(&object);
        auto const *named = std::get_if<value_symbol>(&object);
        std::string_view const spelled =
            text != nullptr    ? store_.string(text->ref)
            : named != nullptr ? symbols_.name(named->id)
                               : std::string_view{};
        if (spelled.size() != 1) {
            signal_error(condition_type::type_error, object, type,
                         "coerce: argument does not designate a character");
            return;
        }
        complete(outcome{value{value_character{spelled.front()}}});
        return;
    }
    auto const shape = sequence_shape_named(type, symbols_);
    if (!shape && !names_standard(type, "SEQUENCE", symbols_)) {
        // The other types TYPEP knows (CONS, SYMBOL, FUNCTION and the rest)
        // COERCE does not make.
        complete(outcome{foundation::parse_error{
            {}, "coerce to this type is not implemented"}});
        return;
    }
    // TYPEP has already answered no, so the object is not a sequence when
    // the type is SEQUENCE.
    bool const sequence = is_false(object, known_) || detail::is_cons(object) ||
                          detail::is_vector(object);
    if (!sequence || !shape) {
        signal_error(condition_type::type_error, object, type,
                     "coerce: argument must be a sequence");
        return;
    }
    if (!all_proper(std::views::single(object), true)) {
        return;
    }
    arg_list one;
    one.push_back(object);
    auto const spelled = spell_sequences(one, 0, 1);
    if (!spelled.has_value()) {
        complete(outcome{spelled.error()});
        return;
    }
    // A string or a vector was spelled into a fresh list; a list was not.
    complete_shaped(*shape, spelled.value()[0], detail::is_vector(object));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::complete_shaped(
    sequence_shape shape, value const &elements, bool owned) -> void {
    switch (shape) {
    case sequence_shape::list:
        complete(outcome{elements});
        return;
    case sequence_shape::vector:
        complete(owned ? to_outcome(store_.make_vector(elements))
                       : detail::make_vector_of(store_, store_.list(elements),
                                                known_));
        return;
    case sequence_shape::string: {
        auto const listed = store_.list(elements);
        auto const stray =
            std::ranges::find_if_not(listed, detail::is_character);
        if (stray != std::ranges::end(listed)) {
            signal_type_error(*stray, "CHARACTER",
                              "a string's elements must be characters");
            return;
        }
        complete(to_outcome(store_.make_string(
            listed | std::views::transform([](value const &element) {
                return std::get<value_character>(element).value;
            }))));
        return;
    }
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::begin_map(
    builtin_op op, arg_list const &args) -> void {
    bool const into = op == builtin_op::map_into;
    value const &result = args[0];
    bool const discards = !into && is_false(result, known_);
    auto const shape = into || discards
                           ? std::optional<sequence_shape>{}
                           : sequence_shape_named(result, symbols_);
    if (!into && !discards && !shape) {
        signal_error(condition_type::error, nil_value(known_),
                     nil_value(known_),
                     "map: the result type must be nil, list, string or "
                     "vector");
        return;
    }
    if (into && !all_proper(std::views::single(result), true)) {
        return;
    }
    int const sequences = args.size() - 2;
    if (!all_proper(args | std::views::drop(2), true)) {
        return;
    }
    // Each string or vector is walked as a fresh list of its elements.
    auto const spelled = spell_sequences(args, 2, sequences);
    if (!spelled.has_value()) {
        complete(outcome{spelled.error()});
        return;
    }
    auto const cursors =
        detail::build_list(store_, spelled.value() | std::views::drop(2),
                           nil_value(known_), known_);
    if (!cursors.has_value()) {
        complete(outcome{cursors.error()});
        return;
    }
    detail::k_walk f{};
    f.function = args[1];
    f.rest = cursors.value();
    f.result = nil_value(known_);
    f.item = nil_value(known_);
    if (into) {
        // The answers go into the result's own places: a list's cells, a
        // vector's element cells, or a string's characters by position.
        f.op = builtin_op::map_into;
        f.item = result;
        f.remaining = detail::sequence_length(store_, result);
        auto const *vector = std::get_if<value_vector>(&result);
        f.current =
            vector != nullptr ? store_.vector_contents(*vector) : result;
    } else {
        // MAP to NIL is MAPC answering nil; to a type, MAPCAR then shaped.
        f.op = discards ? builtin_op::mapc : builtin_op::mapcar;
        f.spells = shape == sequence_shape::string;
        f.vectors = shape == sequence_shape::vector;
    }
    if (push(frame{std::move(f)})) {
        walk_next(std::get<detail::k_walk>(konts_[konts_.size() - 1]));
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::store_mapped(
    detail::k_walk &f, value const &answer) -> bool {
    --f.remaining;
    if (auto const *text = std::get_if<value_string>(&f.item)) {
        auto const *c = std::get_if<value_character>(&answer);
        if (c == nullptr) {
            signal_type_error(answer, "CHARACTER",
                              "a string's elements must be characters");
            return false;
        }
        store_.set_char(text->ref, f.index, c->value);
        ++f.index;
        return true;
    }
    cons_ref const place = as_cons(f.current);
    store_.set_car(place, answer);
    f.current = store_.cell(place).cdr;
    return true;
}
// db64c13b-6c34-41f8-851d-2959b9ff7ece end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::apply_print(
    builtin_op op, arg_list const &args) -> void {
    int const limit = decltype(store_)::string_capacity();
    auto const keep = [this](std::string const &text) {
        complete(to_outcome(store_.make_string(std::string_view{text})));
    };
    auto style = current_style(op != builtin_op::princ_to_string);
    if (!style) {
        return;
    }
    if (op == builtin_op::format_) {
        if (std::holds_alternative<value_string>(args[0])) {
            signal_error(condition_type::error, args[0], nil_value(known_),
                         "format: a string destination is not implemented");
            return;
        }
        // Nil asks for a string; t or a stream names where to write.
        std::optional<value_stream> destination;
        if (!is_false(args[0], known_)) {
            destination = designated_stream(args[0]);
            if (!destination) {
                return;
            }
        }
        auto const *control = std::get_if<value_string>(&args[1]);
        if (control == nullptr) {
            signal_type_error(args[1], "STRING",
                              "format needs a control string");
            return;
        }
        // The control string is copied, since writing the text cannot
        // change the pool but the view must not outlive this step.
        std::string const spelled{store_.string(control->ref)};
        std::vector<value> const arguments(std::next(args.begin(), 2),
                                           args.end());
        bool const line_start = !destination || at_line_start(*destination);
        auto const text = format_text(spelled, arguments, store_, symbols_,
                                      *style, limit, line_start);
        if (!text) {
            if (text.error().storage) {
                complete(
                    outcome{foundation::parse_error{{}, text.error().message}});
                return;
            }
            signal_error(condition_type::error, args[1], nil_value(known_),
                         text.error().message);
            return;
        }
        if (!destination) {
            keep(*text);
        } else if (write_text(*destination, *text)) {
            complete(outcome{nil_value(known_)});
        }
        return;
    }
    if (op == builtin_op::write_to_string) {
        auto const keys =
            read_keys(args, 1, detail::write_keyword_names, 0b111U);
        if (!keys) {
            signal_error(condition_type::program_error, nil_value(known_),
                         nil_value(known_), "bad keyword arguments");
            return;
        }
        if (!style_from_keys(*style, *keys)) {
            return;
        }
    }
    auto const text = print_value(args[0], store_, symbols_, *style, limit);
    if (!text.has_value()) {
        complete(outcome{text.error()});
        return;
    }
    keep(text.value());
}
// 3638f518-4aa1-4847-8552-e1b12840d6d6 end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::style_from_keys(
    print_style &style, std::array<std::optional<value>, 4> const &keys)
    -> bool {
    if (keys[0]) {
        style.escape = !is_false(*keys[0], known_);
    }
    if (keys[1]) {
        auto const *n = std::get_if<value_fixnum>(&*keys[1]);
        if (n == nullptr || n->value < 2 || n->value > 36) {
            signal_type_error(*keys[1], "(INTEGER 2 36)",
                              "the base must be an integer from 2 to 36");
            return false;
        }
        style.base = n->value;
    }
    if (keys[2]) {
        style.radix = !is_false(*keys[2], known_);
    }
    return true;
}

// 7d078747-958c-422e-a47e-232f024685b5
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::standard_output()
    -> foundation::result<value> {
    auto const id = symbol::intern_checked(symbols_, "*STANDARD-OUTPUT*");
    if (!id.has_value()) {
        return id.error();
    }
    if (auto const bound = symbols_.value(id.value())) {
        return *bound;
    }
    return foundation::fmap(
        [this, &id](value const &cell) {
            value const stream{value_stream{as_cons(cell)}};
            symbols_.set_value(id.value(), stream);
            return stream;
        },
        store_.cons(nil_value(known_), nil_value(known_)));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::designated_stream(
    value const &designator) -> std::optional<value_stream> {
    if (auto const *stream = std::get_if<value_stream>(&designator)) {
        return *stream;
    }
    if (!is_false(designator, known_) && !is_symbol(designator, known_.t)) {
        signal_type_error(designator, "(OR STREAM BOOLEAN)",
                          "not a stream designator");
        return std::nullopt;
    }
    // `cl` has no terminal, so t names `*standard-output*` as nil does.
    auto const standard = standard_output();
    if (!standard.has_value()) {
        complete(outcome{standard.error()});
        return std::nullopt;
    }
    if (auto const *stream = std::get_if<value_stream>(&standard.value())) {
        return *stream;
    }
    signal_type_error(standard.value(), "STREAM",
                      "*standard-output* is not a stream");
    return std::nullopt;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::write_text(
    value_stream stream, std::string_view text) -> bool {
    if (!is_false(store_.cell(stream.cell).cdr, known_)) {
        signal_error(condition_type::error, value{stream}, nil_value(known_),
                     "the stream is closed");
        return false;
    }
    if (text.empty()) {
        return true;
    }
    value const written = store_.cell(stream.cell).car;
    auto const added =
        foundation::and_then(store_.make_string(text), [&](value const &piece) {
            return store_.cons(piece, written);
        });
    if (!added.has_value()) {
        complete(outcome{added.error()});
        return false;
    }
    store_.set_car(stream.cell, added.value());
    return true;
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::at_line_start(value_stream stream) const
    -> bool {
    value const &written = store_.cell(stream.cell).car;
    if (is_false(written, known_)) {
        return true;
    }
    // The latest string is never empty.
    value const &latest = store_.cell(as_cons(written)).car;
    return store_.string(std::get<value_string>(latest).ref).back() == '\n';
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::take_output(value_stream stream)
    -> void {
    // The strings are kept latest first, so they are joined in reverse.
    auto const pieces = store_.list(store_.cell(stream.cell).car) |
                        std::ranges::to<std::vector<value>>();
    std::string const joined = std::ranges::fold_left(
        pieces | std::views::reverse, std::string{},
        [this](std::string text, value const &piece) {
            text += store_.string(std::get<value_string>(piece).ref);
            return text;
        });
    auto const made = store_.make_string(std::string_view{joined});
    if (made.has_value()) {
        store_.set_car(stream.cell, nil_value(known_));
    }
    complete(to_outcome(made));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::apply_stream(
    builtin_op op, arg_list const &args) -> void {
    if (op == builtin_op::make_string_output_stream) {
        complete(to_outcome(foundation::fmap(
            [](value const &cell) {
                return value{value_stream{as_cons(cell)}};
            },
            store_.cons(nil_value(known_), nil_value(known_)))));
        return;
    }
    if (op == builtin_op::streamp) {
        complete(outcome{boolean_value(
            std::holds_alternative<value_stream>(args[0]), known_)});
        return;
    }
    // The optional stream argument, after @p first arguments.
    auto const stream_after = [&](int first) {
        return designated_stream(args.size() > first ? args[first]
                                                     : nil_value(known_));
    };
    switch (op) {
    case builtin_op::get_output_stream_string:
    case builtin_op::output_stream_p:
    case builtin_op::input_stream_p:
    case builtin_op::open_stream_p:
    case builtin_op::close: {
        auto const *stream = std::get_if<value_stream>(&args[0]);
        if (stream == nullptr) {
            signal_type_error(args[0], "STREAM", "not a stream");
            return;
        }
        if (op == builtin_op::get_output_stream_string) {
            take_output(*stream);
            return;
        }
        if (op == builtin_op::close) {
            if (!read_keys(args, 1, detail::close_keyword_names, 0b1U)) {
                signal_error(condition_type::program_error, nil_value(known_),
                             nil_value(known_), "bad keyword arguments");
                return;
            }
            store_.set_cdr(stream->cell, boolean_value(true, known_));
            complete(outcome{boolean_value(true, known_)});
            return;
        }
        bool const open = is_false(store_.cell(stream->cell).cdr, known_);
        complete(
            outcome{boolean_value(op == builtin_op::output_stream_p ||
                                      (op == builtin_op::open_stream_p && open),
                                  known_)});
        return;
    }
    case builtin_op::write_char: {
        auto const *character = std::get_if<value_character>(&args[0]);
        if (character == nullptr) {
            signal_type_error(args[0], "CHARACTER", "not a character");
            return;
        }
        auto const stream = stream_after(1);
        if (stream &&
            write_text(*stream, std::string_view{&character->value, 1})) {
            complete(outcome{args[0]});
        }
        return;
    }
    case builtin_op::terpri: {
        auto const stream = stream_after(0);
        if (stream && write_text(*stream, "\n")) {
            complete(outcome{nil_value(known_)});
        }
        return;
    }
    case builtin_op::fresh_line: {
        auto const stream = stream_after(0);
        if (!stream) {
            return;
        }
        bool const needed = !at_line_start(*stream);
        if (!needed || write_text(*stream, "\n")) {
            complete(outcome{boolean_value(needed, known_)});
        }
        return;
    }
    case builtin_op::write_string:
    case builtin_op::write_line: {
        auto const *text = std::get_if<value_string>(&args[0]);
        if (text == nullptr) {
            signal_type_error(args[0], "STRING", "not a string");
            return;
        }
        auto const keys =
            read_keys(args, std::min(2, static_cast<int>(args.size())),
                      detail::bound_keyword_names, 0b11U);
        if (!keys) {
            signal_error(condition_type::program_error, nil_value(known_),
                         nil_value(known_), "bad keyword arguments");
            return;
        }
        auto const stream = stream_after(1);
        if (!stream) {
            return;
        }
        auto const bounds =
            read_bounds((*keys)[0], (*keys)[1], text->ref.length);
        if (!bounds) {
            return;
        }
        std::string written{store_.string(text->ref).substr(
            bounds->first, bounds->second - bounds->first)};
        if (op == builtin_op::write_line) {
            written += '\n';
        }
        if (write_text(*stream, written)) {
            complete(outcome{args[0]});
        }
        return;
    }
    default:
        break;
    }
    // PRIN1, PRINC, PRINT and WRITE.
    auto style = current_style(op != builtin_op::princ);
    if (!style) {
        return;
    }
    std::optional<value_stream> stream;
    if (op == builtin_op::write_) {
        auto const keys =
            read_keys(args, 1, detail::write_keyword_names, 0b1111U);
        if (!keys) {
            signal_error(condition_type::program_error, nil_value(known_),
                         nil_value(known_), "bad keyword arguments");
            return;
        }
        if (!style_from_keys(*style, *keys)) {
            return;
        }
        stream = designated_stream((*keys)[3].value_or(nil_value(known_)));
    } else {
        stream = stream_after(1);
    }
    if (!stream) {
        return;
    }
    auto const text = print_value(args[0], store_, symbols_, *style,
                                  decltype(store_)::string_capacity());
    if (!text.has_value()) {
        complete(outcome{text.error()});
        return;
    }
    // PRINT starts a line and ends with a space (CLHS 22.3.1).
    std::string const written =
        op == builtin_op::print ? "\n" + text.value() + " " : text.value();
    if (write_text(*stream, written)) {
        complete(outcome{args[0]});
    }
}
// 7d078747-958c-422e-a47e-232f024685b5 end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::apply_text(
    builtin_op op, arg_list const &args) -> void {
    if (op == builtin_op::make_array) {
        apply_make_array(args);
        return;
    }
    if (op == builtin_op::concatenate) {
        apply_concatenate(args);
        return;
    }
    if (op == builtin_op::fill) {
        apply_fill(args);
        return;
    }
    if (op == builtin_op::replace) {
        apply_replace(args);
        return;
    }
    if (converts_in_place(op)) {
        apply_case_in_place(*case_conversion_of(op), args);
        return;
    }
    if (auto const ends = trimmed_ends_of(op)) {
        apply_trim(*ends, args);
        return;
    }
    if (op == builtin_op::make_string) {
        auto const size = detail::as_index(args[0]);
        if (!size) {
            signal_type_error(args[0], "INTEGER",
                              "make-string needs a nonnegative size");
            return;
        }
        auto const keys =
            read_keys(args, 1, detail::make_string_keyword_names, 0b11U);
        if (!keys) {
            signal_error(condition_type::program_error, nil_value(known_),
                         nil_value(known_), "bad keyword arguments");
            return;
        }
        value const initial = (*keys)[0].value_or(value{value_character{'\0'}});
        auto const fill = detail::as_character(initial);
        if (!fill) {
            signal_type_error(initial, "CHARACTER",
                              "the initial element must be a character");
            return;
        }
        complete(
            to_outcome(store_.make_string(std::views::repeat(*fill, *size))));
        return;
    }
    auto const text = designated_text(args[0]);
    if (!text) {
        signal_type_error(args[0], "STRING",
                          "argument must be a string designator");
        return;
    }
    if (op == builtin_op::string) {
        if (std::holds_alternative<value_string>(args[0])) {
            complete(outcome{args[0]});
            return;
        }
        complete(to_outcome(store_.make_string(*text)));
        return;
    }
    if (auto const wanted = case_conversion_of(op)) {
        auto const keys =
            read_keys(args, 1, detail::bound_keyword_names, 0b11U);
        if (!keys) {
            signal_error(condition_type::program_error, nil_value(known_),
                         nil_value(known_), "bad keyword arguments");
            return;
        }
        int const length = static_cast<int>(text->size());
        auto const bounds = read_bounds((*keys)[0], (*keys)[1], length);
        if (!bounds) {
            return;
        }
        complete(to_outcome(store_.make_string(
            std::views::iota(0, length) | std::views::transform([&](int index) {
                return converted_char(*wanted, *text, bounds->first,
                                      bounds->second, index);
            }))));
        return;
    }
    auto const other = designated_text(args[1]);
    if (!other) {
        signal_type_error(args[1], "STRING",
                          "argument must be a string designator");
        return;
    }
    auto const keys =
        read_keys(args, 2, detail::compare_keyword_names, 0b1111U);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    auto const left =
        read_bounds((*keys)[0], (*keys)[1], static_cast<int>(text->size()));
    if (!left) {
        return;
    }
    auto const right =
        read_bounds((*keys)[2], (*keys)[3], static_cast<int>(other->size()));
    if (!right) {
        return;
    }
    auto const [order, fold] = *string_order_of(op);
    auto const index = compare_text(
        order, fold, text->substr(left->first, left->second - left->first),
        other->substr(right->first, right->second - right->first));
    if (order == text_order::equal) {
        complete(outcome{boolean_value(index.has_value(), known_)});
        return;
    }
    complete(outcome{index ? value{value_fixnum{left->first + *index}}
                           : nil_value(known_)});
}
// b2972979-fc8c-4837-aee0-b436a39fcfe4 end

// 8b8be8a2-3457-4e5b-af6f-8e50ceb7e097
namespace detail {

/// The characters of @p text as objects, as a list or a vector holds them.
[[nodiscard]] constexpr auto character_objects(std::string_view text) {
    return text | std::views::transform(
                      [](char c) { return value{value_character{c}}; });
}

} // namespace detail

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::apply_fill(arg_list const &args)
    -> void {
    if (!all_proper(args | std::views::take(1), true)) {
        return;
    }
    auto const keys = read_keys(args, 2, detail::bound_keyword_names, 0b11U);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    auto const bounds = read_bounds((*keys)[0], (*keys)[1],
                                    detail::sequence_length(store_, args[0]));
    if (!bounds) {
        return;
    }
    auto const [start, end] = *bounds;
    if (auto const *text = std::get_if<value_string>(&args[0])) {
        auto const c = detail::as_character(args[1]);
        if (!c) {
            signal_type_error(args[1], "CHARACTER",
                              "a string holds only characters");
            return;
        }
        std::ranges::fill(
            store_.characters(text->ref).subspan(start, end - start), *c);
        complete(outcome{args[0]});
        return;
    }
    detail::store_elements(
        store_,
        detail::follow_cdrs(store_, detail::listed(store_, args[0]), start)
            .tail,
        std::views::repeat(args[1], end - start));
    complete(outcome{args[0]});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::apply_replace(arg_list const &args)
    -> void {
    if (!all_proper(args | std::views::take(2), true)) {
        return;
    }
    auto const keys =
        read_keys(args, 2, detail::compare_keyword_names, 0b1111U);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    auto const into = read_bounds((*keys)[0], (*keys)[1],
                                  detail::sequence_length(store_, args[0]));
    if (!into) {
        return;
    }
    auto const from = read_bounds((*keys)[2], (*keys)[3],
                                  detail::sequence_length(store_, args[1]));
    if (!from) {
        return;
    }
    int const count =
        std::min(into->second - into->first, from->second - from->first);
    auto const *target = std::get_if<value_string>(&args[0]);
    auto const *source = std::get_if<value_string>(&args[1]);
    if (target != nullptr && source != nullptr) {
        // Two strings overlap only if they are the same string, and then
        // copying away from the overlap reads each character before it is
        // overwritten, as if the source were copied first (CLHS REPLACE).
        auto const to =
            store_.characters(target->ref).subspan(into->first, count);
        auto const read =
            store_.characters(source->ref).subspan(from->first, count);
        if (to.data() <= read.data()) {
            std::ranges::copy(read, to.begin());
        } else {
            std::ranges::copy_backward(read, to.end());
        }
        complete(outcome{args[0]});
        return;
    }
    auto const elements = [&] {
        return store_.list(detail::listed(store_, args[1])) |
               std::views::drop(from->first) | std::views::take(count);
    };
    if (target != nullptr) {
        // The source is a list or a vector, so not the target: each element
        // is checked to be a character before any is stored.
        auto checked = elements();
        auto const bad = std::ranges::find_if(checked, [](value const &v) {
            return !detail::as_character(v).has_value();
        });
        if (bad != std::ranges::end(checked)) {
            signal_type_error(*bad, "CHARACTER",
                              "a string holds only characters");
            return;
        }
        std::ranges::transform(
            elements(), store_.characters(target->ref).begin() + into->first,
            [](value const &v) { return *detail::as_character(v); });
        complete(outcome{args[0]});
        return;
    }
    value const &list = detail::listed(store_, args[0]);
    value const start = detail::follow_cdrs(store_, list, into->first).tail;
    if (source != nullptr) {
        detail::store_elements(
            store_, start,
            detail::character_objects(
                store_.string(source->ref).substr(from->first, count)));
        complete(outcome{args[0]});
        return;
    }
    value const &other = detail::listed(store_, args[1]);
    bool const same = detail::is_cons(list) && detail::is_cons(other) &&
                      as_cons(list) == as_cons(other);
    if (!same || into->first <= from->first) {
        // Reading ahead of the stores, or from another list, reads each
        // element before it is overwritten.
        detail::store_elements(store_, start, elements());
        complete(outcome{args[0]});
        return;
    }
    // The same list, copied to later positions: each element is moved from
    // the last back, so no element is overwritten before it is read. Each
    // move reads one position and writes another, a scatter, so it is
    // indexed.
    std::ranges::for_each(
        std::views::iota(0, count) | std::views::reverse, [&](int offset) {
            value const moved =
                store_
                    .cell(as_cons(
                        detail::follow_cdrs(store_, list, from->first + offset)
                            .tail))
                    .car;
            store_.set_car(
                as_cons(detail::follow_cdrs(store_, list, into->first + offset)
                            .tail),
                moved);
        });
    complete(outcome{args[0]});
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::apply_case_in_place(
    text_case wanted, arg_list const &args) -> void {
    auto const *text = std::get_if<value_string>(&args[0]);
    if (text == nullptr) {
        signal_type_error(args[0], "STRING", "argument must be a string");
        return;
    }
    auto const keys = read_keys(args, 1, detail::bound_keyword_names, 0b11U);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    auto const bounds = read_bounds((*keys)[0], (*keys)[1], text->ref.length);
    if (!bounds) {
        return;
    }
    auto const chars = store_.characters(text->ref);
    std::string_view const view{chars.data(), chars.size()};
    // Each character is converted after the one before it, which
    // capitalizing reads; converting case keeps a letter a letter and a
    // digit a digit, so what it reads still says where a word starts.
    std::ranges::transform(std::views::iota(bounds->first, bounds->second),
                           chars.begin() + bounds->first, [&](int index) {
                               return converted_char(wanted, view,
                                                     bounds->first,
                                                     bounds->second, index);
                           });
    complete(outcome{args[0]});
}
// 8b8be8a2-3457-4e5b-af6f-8e50ceb7e097 end

// 961789b3-830f-49ab-8c6e-925b01575539
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::spell_sequences(arg_list const &args,
                                                        int first, int count)
    -> foundation::result<arg_list> {
    return foundation::fold_left_short(
        std::views::enumerate(args), arg_list{},
        [this, first, count](arg_list spelled, auto const &numbered)
            -> foundation::result<arg_list> {
            auto const &[position, argument] = numbered;
            auto const *text = std::get_if<value_string>(&argument);
            auto const *vector = std::get_if<value_vector>(&argument);
            if ((text == nullptr && vector == nullptr) || position < first ||
                position >= first + count) {
                spelled.push_back(argument);
                return spelled;
            }
            auto const list =
                vector != nullptr
                    ? detail::build_list(
                          store_, store_.list(store_.vector_contents(*vector)),
                          nil_value(known_), known_)
                    : detail::build_list(store_,
                                         store_.string(text->ref) |
                                             std::views::transform([](char c) {
                                                 return value{
                                                     value_character{c}};
                                             }),
                                         nil_value(known_), known_);
            if (!list.has_value()) {
                return list.error();
            }
            spelled.push_back(list.value());
            return spelled;
        });
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::apply_concatenate(arg_list const &args)
    -> void {
    auto const shape = sequence_shape_named(args[0], symbols_);
    if (!shape) {
        signal_error(
            condition_type::error, nil_value(known_), nil_value(known_),
            "concatenate: the result type must be list, string or vector");
        return;
    }
    auto const sequences = args | std::views::drop(1);
    if (!all_proper(sequences, true)) {
        return;
    }
    auto const spelled = spell_sequences(args, 1, args.size() - 1);
    if (!spelled.has_value()) {
        complete(outcome{spelled.error()});
        return;
    }
    // Each sequence is copied onto the front of the copies of those after
    // it, so the result shares no cell with an argument.
    auto const joined = foundation::fold_left_short(
        spelled.value() | std::views::drop(1) | std::views::reverse,
        nil_value(known_), [this](value tail, value const &sequence) {
            return detail::build_list(store_, store_.list(sequence),
                                      std::move(tail), known_);
        });
    if (!joined.has_value()) {
        complete(outcome{joined.error()});
        return;
    }
    // The joined list is the machine's own fresh copy.
    complete_shaped(*shape, joined.value(), true);
}

// f554b795-8760-42c6-bd11-e787330836a8
template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::apply_make_array(arg_list const &args)
    -> void {
    // A dimension is a size, or a list of one size; more dimensions than
    // one make an array that is not a vector, and there are none yet.
    value const &dimension = args[0];
    auto const *dimensions = std::get_if<value_cons>(&dimension);
    bool const one = dimensions != nullptr &&
                     is_false(store_.cell(dimensions->ref).cdr, known_);
    if (dimensions != nullptr && !one) {
        signal_error(condition_type::error, nil_value(known_),
                     nil_value(known_),
                     "make-array: only one dimension is supported");
        return;
    }
    value const &given = one ? store_.cell(dimensions->ref).car : dimension;
    auto const size = detail::as_index(given);
    if (!size) {
        signal_type_error(given, "INTEGER",
                          "make-array needs a nonnegative size");
        return;
    }
    auto const keys =
        read_keys(args, 1, detail::make_array_keyword_names, 0b11U);
    if (!keys || ((*keys)[0] && (*keys)[1])) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    if (!(*keys)[1]) {
        value const fill = (*keys)[0].value_or(nil_value(known_));
        complete(detail::make_vector_of(store_, std::views::repeat(fill, *size),
                                        known_));
        return;
    }
    value const &contents = *(*keys)[1];
    if (!all_proper(std::views::single(contents), true)) {
        return;
    }
    if (detail::sequence_length(store_, contents) != *size) {
        signal_error(condition_type::error, nil_value(known_),
                     nil_value(known_),
                     "make-array: the initial contents are not the size");
        return;
    }
    arg_list one_sequence;
    one_sequence.push_back(contents);
    auto const spelled = spell_sequences(one_sequence, 0, 1);
    if (!spelled.has_value()) {
        complete(outcome{spelled.error()});
        return;
    }
    // A spelled string or vector is already a fresh list; a list is
    // copied, so the vector shares no cell with the program's list.
    value const &elements = spelled.value()[0];
    complete(
        detail::is_vector(contents)
            ? to_outcome(store_.make_vector(elements))
            : detail::make_vector_of(store_, store_.list(elements), known_));
}
// f554b795-8760-42c6-bd11-e787330836a8 end

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::apply_trim(
    std::pair<bool, bool> ends, arg_list const &args) -> void {
    value const &bag = args[0];
    if (!all_proper(args | std::views::take(1), true)) {
        return;
    }
    auto const text = designated_text(args[1]);
    if (!text) {
        signal_type_error(args[1], "STRING",
                          "argument must be a string designator");
        return;
    }
    auto const *bag_text = std::get_if<value_string>(&bag);
    auto const in_bag = [this, &bag, bag_text](char c) {
        if (bag_text != nullptr) {
            return store_.string(bag_text->ref).contains(c);
        }
        return std::ranges::any_of(
            store_.list(detail::listed(store_, bag)), [c](value const &v) {
                auto const *character = std::get_if<value_character>(&v);
                return character != nullptr && character->value == c;
            });
    };
    int const length = static_cast<int>(text->size());
    int const start =
        ends.first ? static_cast<int>(std::ranges::find_if_not(*text, in_bag) -
                                      text->begin())
                   : 0;
    auto const backward = *text | std::views::reverse;
    int const trailing =
        ends.second
            ? static_cast<int>(std::ranges::find_if_not(backward, in_bag) -
                               backward.begin())
            : 0;
    int const end = std::max(length - trailing, start);
    complete(to_outcome(store_.make_string(text->substr(start, end - start))));
}
// 961789b3-830f-49ab-8c6e-925b01575539 end

// 4b34ee34-c1b0-4d7a-a291-312a1ca2372f
namespace detail {

/// The keywords SEARCH and MISMATCH accept, in order. The first three are
/// where @ref walk_keyword_names has them, so that a test is chosen from
/// either by the same @ref choose_test.
inline constexpr std::array<std::string_view, 8> match_keyword_names{
    ":TEST",   ":TEST-NOT", ":KEY",    ":FROM-END",
    ":START1", ":END1",     ":START2", ":END2"};

static_assert(match_keyword_names[test_keyword] ==
                  walk_keyword_names[test_keyword] &&
              match_keyword_names[test_not_keyword] ==
                  walk_keyword_names[test_not_keyword] &&
              match_keyword_names[key_keyword] ==
                  walk_keyword_names[key_keyword]);

/// Indexes into @ref match_keyword_names past the test and key.
enum match_keyword : unsigned char {
    match_from_end = 3,
    match_start1,
    match_end1,
    match_start2,
    match_end2
};

} // namespace detail

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::bounded_elements(
    value const &sequence, std::pair<int, int> bounds, bool reversed)
    -> foundation::result<value> {
    auto const elements =
        store_.list(detail::follow_cdrs(store_, sequence, bounds.first).tail) |
        std::views::take(bounds.second - bounds.first);
    if (!reversed) {
        return detail::build_list(store_, elements, nil_value(known_), known_);
    }
    return foundation::fold_left_short(
        elements, nil_value(known_),
        [this](value backwards, value const &element) {
            return store_.cons(element, std::move(backwards));
        });
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::begin_match(
    builtin_op op, arg_list const &given) -> void {
    auto const keys = read_keys(given, 2, detail::match_keyword_names, 0xFFU);
    if (!keys) {
        signal_error(condition_type::program_error, nil_value(known_),
                     nil_value(known_), "bad keyword arguments");
        return;
    }
    auto const test = choose_test(*keys);
    if (!test) {
        return;
    }
    if (!all_proper(given | std::views::take(2), true)) {
        return;
    }
    auto const first =
        read_bounds((*keys)[detail::match_start1], (*keys)[detail::match_end1],
                    detail::sequence_length(store_, given[0]));
    if (!first) {
        return;
    }
    auto const second =
        read_bounds((*keys)[detail::match_start2], (*keys)[detail::match_end2],
                    detail::sequence_length(store_, given[1]));
    if (!second) {
        return;
    }
    auto const spelled = spell_sequences(given, 0, 2);
    if (!spelled.has_value()) {
        complete(outcome{spelled.error()});
        return;
    }
    value const nil = nil_value(known_);
    bool const from_end =
        !is_false((*keys)[detail::match_from_end].value_or(nil), known_);
    // MISMATCH from the end compares the two from their last elements.
    bool const reversed = op == builtin_op::mismatch && from_end;
    auto const left = bounded_elements(spelled.value()[0], *first, reversed);
    if (!left.has_value()) {
        complete(outcome{left.error()});
        return;
    }
    auto const right = bounded_elements(spelled.value()[1], *second, reversed);
    if (!right.has_value()) {
        complete(outcome{right.error()});
        return;
    }
    detail::k_match f{};
    f.op = op;
    f.test = test->first;
    f.negate = test->second;
    f.from_end = from_end;
    f.key = (*keys)[detail::key_keyword].value_or(nil);
    f.first = left.value();
    f.second = right.value();
    f.start1 = first->first;
    f.end1 = first->second;
    f.start2 = second->first;
    if (op == builtin_op::search) {
        int const length1 = first->second - first->first;
        int const length2 = second->second - second->first;
        if (length1 > length2) {
            complete(outcome{nil});
            return;
        }
        f.last_candidate = length2 - length1;
        f.candidate = from_end ? f.last_candidate : 0;
    }
    f.left = f.first;
    f.right = detail::follow_cdrs(store_, f.second, f.candidate).tail;
    if (push(frame{std::move(f)})) {
        match_next(std::get<detail::k_match>(konts_[konts_.size() - 1]));
    }
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::match_next(detail::k_match &f) -> void {
    bool const left_done = !detail::is_cons(f.left);
    bool const right_done = !detail::is_cons(f.right);
    if (f.op == builtin_op::search && left_done) {
        walk_return(value{value_fixnum{f.start2 + f.candidate}});
        return;
    }
    if (left_done && right_done) {
        walk_return(nil_value(known_));
        return;
    }
    if (left_done || right_done) {
        match_decide(f, false);
        return;
    }
    value const element = store_.cell(as_cons(f.left)).car;
    if (!is_false(f.key, known_)) {
        f.stage = detail::match_stage::left_key;
        arg_list args;
        args.push_back(element);
        call_designator(f.key, std::move(args));
        return;
    }
    f.left_key = element;
    f.stage = detail::match_stage::right_key;
    match_keyed(f, store_.cell(as_cons(f.right)).car);
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto machine<Limits, CoreTree, SymbolTable>::match_keyed(
    detail::k_match &f, value const &answer) -> void {
    arg_list args;
    if (f.stage == detail::match_stage::left_key) {
        f.left_key = answer;
        f.stage = detail::match_stage::right_key;
        args.push_back(store_.cell(as_cons(f.right)).car);
        call_designator(f.key, std::move(args));
        return;
    }
    f.stage = detail::match_stage::test;
    args.push_back(f.left_key);
    args.push_back(answer);
    call_designator(f.test, std::move(args));
}

template <limits Limits, class CoreTree, class SymbolTable>
constexpr auto
machine<Limits, CoreTree, SymbolTable>::match_decide(detail::k_match &f,
                                                     bool matched) -> void {
    if (matched) {
        f.left = store_.cell(as_cons(f.left)).cdr;
        f.right = store_.cell(as_cons(f.right)).cdr;
        ++f.matched;
        match_next(f);
        return;
    }
    if (f.op == builtin_op::mismatch) {
        walk_return(value{value_fixnum{f.from_end ? f.end1 - f.matched
                                                  : f.start1 + f.matched}});
        return;
    }
    f.candidate += f.from_end ? -1 : 1;
    if (f.candidate < 0 || f.candidate > f.last_candidate) {
        walk_return(nil_value(known_));
        return;
    }
    f.left = f.first;
    f.right = detail::follow_cdrs(store_, f.second, f.candidate).tail;
    f.matched = 0;
    match_next(f);
}
// 4b34ee34-c1b0-4d7a-a291-312a1ca2372f end

} // namespace smd::cl::eval

#endif
