// src/smd/cps/core_plan.hpp                                          -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CORE_PLAN_HPP
#define SRC_SMD_CPS_CORE_PLAN_HPP

#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/floating.hpp>
#include <smd/cl/eval/print.hpp>
#include <smd/cl/eval/rational.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/foundation/topo_fold.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cps/core_source.hpp>
#include <smd/cps/program_tag.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <functional>
#include <meta>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

/// The flat form of a core tree that <smd/cps/core_program.hpp> turns into
/// code.
///
/// A program is a stack machine's code, laid out in the order the source is
/// evaluated. Every value has a place in one frame, given by how deeply its
/// term is nested, and a variable bound by a `lambda` that is applied where
/// it is written *is* the place its argument was evaluated to. A read of a
/// variable copies it to the place of the term that reads it, so the read
/// happens where the source has it, and nothing evaluated later can change
/// what was read.
///
/// The code is cut into instructions at its serious terms and at the
/// conditionals that contain one. Everything between two cuts is evaluated in
/// direct style.
namespace smd::cps {

/// Where a program is cut into instructions, which is to say which terms are
/// serious.
enum class cut : unsigned char {
    /// A term is serious if control can leave it and come back. No term of
    /// this subset can: a builtin that signals leaves for good, because no
    /// restart returns a value to it. So a whole program is one instruction.
    suspensions,
    /// A builtin that can signal is serious too, and completes a continuation
    /// receiver on the value channel or on the error channel.
    signals
};

/// What one step does. The operands named here are members of @ref core_step.
enum class core_step_kind : unsigned char {
    // Load a constant.
    fixnum,       ///< The fixnum @c first.
    character,    ///< The character @c first.
    symbol,       ///< The symbol whose id is @c first.
    single_float, ///< The bits @c first.
    double_float, ///< The bits @c first (low) and @c second (high).
    string,       ///< A new string of the @c first characters at @c text.
    bignum,       ///< The @c first digits at @c digits, negative if
                  ///< @c second is not zero.
    // Compute.
    copy,   ///< Copy the value in place @c first.
    apply,  ///< Apply @c op to the @c first values from @c place.
    signal, ///< Leave with the diagnostic @c text.
    // Move about inside one instruction, always forward.
    skip_if_nil, ///< Go on at step @c target if @c place holds `nil`.
    skip,        ///< Go on at step @c target.
    // End an instruction.
    perform, ///< As @c apply, by way of the continuation.
    branch,  ///< Go to step @c target if @c place holds `nil`, or go on.
    jump,    ///< Go to step @c target.
    finish   ///< Complete the program with the value in @c place.
};

/// Whether a step of this kind is the last of its instruction.
[[nodiscard]] constexpr auto ends_instruction(core_step_kind kind) -> bool;

/// One step.
///
/// It is made of scalars, and not of an `eval::value`: that is a
/// `std::variant`, which is not a structural type, so nothing that holds one
/// can be a template argument or go through `define_static_array`.
struct core_step {
    core_step_kind kind{};     ///< What to do.
    cl::eval::builtin_op op{}; ///< For @c apply and @c perform.
    bool guarded{};            ///< Whether a @c skip can pass over this step.
    int place{};               ///< Where the value goes, or is.
    int first{};               ///< See @ref core_step_kind.
    int second{};              ///< See @ref core_step_kind.
    int target{};              ///< See @ref core_step_kind.
    char const *text{};        ///< Null-terminated.
    cl::eval::bignum_digit const *digits{}; ///< Least significant first.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_step const &, core_step const &)
        -> bool = default;
};

/// Some consecutive steps to run in direct style, and how control leaves.
struct core_instruction {
    int first{}; ///< The first step.
    int count{}; ///< How many, without the one that ends the instruction.
    /// How it ends: a kind for which @ref ends_instruction holds. An
    /// instruction that only falls through to the next one ends in a @c jump.
    core_step_kind end{};
    int last{};     ///< The step that ends it, if its end is not a fall.
    int next{};     ///< The instruction that follows, for all but @c finish.
    int when_nil{}; ///< The instruction for `nil`, for @c branch.

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_instruction, core_instruction)
        -> bool = default;
};

/// A whole program.
///
/// Both arrays are members, which GCC indexes in constant time in a constant
/// expression. There are never more instructions than steps.
template <int StepCount>
struct core_plan {
    std::array<core_step, StepCount> steps{};
    std::array<core_instruction, StepCount> instructions{};
    int instruction_count{};            ///< How many of the array are used.
    int width{};                        ///< Places the frame needs.
    cl::eval::standard_symbols known{}; ///< `NIL` and `T`.
};

/// The name of the first form in @p program that the compiler does not
/// support, or an empty view. A call to a function that is not supported is
/// named by the function, and any other form by its core tag.
///
/// "First" is the outermost of the forms that are evaluated first. This is
/// `constexpr` and not `consteval` so that the corpus can be counted at
/// runtime.
template <core_capacity Capacity>
[[nodiscard]] constexpr auto
first_unsupported(elaborated_program<Capacity> const &program)
    -> std::string_view;

/// Plans the program @p Tag stands for.
/// @pre it elaborated, and all of it is supported
template <program_tag Tag, cut Cut>
[[nodiscard]] consteval auto make_core_plan();

/// The plan of the program @p Tag stands for. Every use shares this one
/// evaluation of the planner.
template <program_tag Tag, cut Cut>
inline constexpr auto core_plan_of = make_core_plan<Tag, Cut>();

namespace detail {

/// How a term's code is laid out, synthesized from its children. Steps are
/// counted from the term's first, and places from its own.
template <int MaxChildren>
struct core_layout {
    /// Where the code and the value of one child go.
    struct slot {
        int start{};
        int place{};
    };

    int steps{};    ///< How many steps.
    int width{1};   ///< Places used.
    bool serious{}; ///< Whether it contains a serious term.
    bool split{};   ///< Whether it is an `if` whose arms are instructions.
    std::array<slot, MaxChildren> children{};
};

/// Where a term's code and value go, inherited from its parent.
struct core_placement {
    bool reached{}; ///< Whether it is part of the program.
    bool guarded{}; ///< Whether it is in the arm of a direct conditional.
    int start{};    ///< Its first step.
    int place{};    ///< Where its value goes.
    int lambda{-1}; ///< The innermost `lambda` around it, or -1.
    int visible{};  ///< How many of that `lambda`'s names it can see.
};

/// Whether @p op always gives one value, and gives it from its arguments and
/// the heap alone.
[[nodiscard]] constexpr auto is_pure(cl::eval::builtin_op op) -> bool;

/// Whether calling @p op with @p given arguments can signal. A builtin that
/// allocates can, because the heap may be full.
[[nodiscard]] constexpr auto can_signal(cl::eval::builtin_op op, int given)
    -> bool;

/// Whether @p Cut makes a call of @p op with @p count arguments serious.
template <cut Cut>
[[nodiscard]] constexpr auto is_serious(cl::eval::builtin_op op, int count)
    -> bool;

/// The `lambda` that @p call applies, if it is one written in place.
template <class Tree>
[[nodiscard]] constexpr auto
applied_lambda(Tree const &tree, typename Tree::branch_type const &call)
    -> cl::core::core_lambda const *;

/// The position of the callable among the children of the call @p call.
template <class Branch>
[[nodiscard]] constexpr auto callee_ordinal(Branch const &call) -> int;

/// Whether @p lambda has only required and `&aux` parameters, none special.
[[nodiscard]] constexpr auto binds_simply(cl::core::core_lambda const &lambda)
    -> bool;

/// How many names @p lambda binds.
[[nodiscard]] constexpr auto bound_count(cl::core::core_lambda const &lambda)
    -> int;

/// The name that @p lambda binds at @p position.
[[nodiscard]] constexpr auto bound_name(cl::core::core_lambda const &lambda,
                                        int position) -> cl::symbol::symbol_id;

/// The builtin that @p tag calls, or empty if its name has no definition.
template <class Symbols>
[[nodiscard]] constexpr auto called_builtin(Symbols const &symbols,
                                            cl::core::core_call tag)
    -> std::optional<cl::eval::builtin_op>;

/// The rational that a numeric literal spells, or empty for a float and for a
/// spelling with a denominator of zero.
[[nodiscard]] constexpr auto literal_rational(cl::core::core_number const &leaf)
    -> std::optional<cl::eval::rational>;

/// The layout of the branch @p node from those of its children.
template <cut Cut, core_capacity Capacity, class Layouts, class Branch>
[[nodiscard]] constexpr auto
lay_out(elaborated_program<Capacity> const &program, Layouts const &done,
        Branch const &node) -> typename Layouts::value_type;

/// The layout of every node.
template <cut Cut, core_capacity Capacity>
[[nodiscard]] constexpr auto
lay_out_terms(elaborated_program<Capacity> const &program);

/// The placement of every node.
template <core_capacity Capacity, class Layouts>
[[nodiscard]] constexpr auto
place_terms(elaborated_program<Capacity> const &program,
            Layouts const &layouts);

/// The name of the form at node @p index if it is not supported.
template <core_capacity Capacity>
[[nodiscard]] constexpr auto
unsupported_at(elaborated_program<Capacity> const &program, int index)
    -> std::string_view;

/// The place of the lexical variable @p id where @p where can see it.
template <class Tree, class Placements>
[[nodiscard]] constexpr auto
find_variable(Tree const &tree, Placements const &places,
              core_placement const &where, cl::symbol::symbol_id id)
    -> std::optional<int>;

/// The value the variable @p id has when no form of the program binds it.
template <core_capacity Capacity>
[[nodiscard]] constexpr auto
global_value(elaborated_program<Capacity> const &program,
             cl::symbol::symbol_id id) -> std::optional<cl::eval::value>;

/// The step that signals @p message.
[[nodiscard]] consteval auto signal_step(std::string_view message) -> core_step;

/// The step that loads @p constant.
/// @pre it is not a handle into a heap
[[nodiscard]] constexpr auto load_step(cl::eval::value const &constant)
    -> core_step;

/// The step that loads @p number.
[[nodiscard]] consteval auto load_step(cl::eval::bignum const &number)
    -> core_step;

/// The steps of a literal that takes more than its own bits, relative to its
/// own place.
[[nodiscard]] consteval auto literal_steps(cl::core::core_number const &leaf)
    -> std::vector<core_step>;

/// Writes steps where the nodes of a tree are placed.
template <cut Cut, core_capacity Capacity>
struct step_writer;

/// The steps of a whole program, in order, ending with a @c finish.
template <cut Cut, core_capacity Capacity>
[[nodiscard]] consteval auto
write_steps(elaborated_program<Capacity> const &program)
    -> std::vector<core_step>;

/// The steps of the program @p Tag stands for.
template <program_tag Tag, cut Cut>
[[nodiscard]] consteval auto write_program() -> std::vector<core_step>;

/// The steps of the program @p Tag stands for, in static storage. They are a
/// constant of their own because `-fconstexpr-ops-limit` applies to each
/// constant expression separately.
template <program_tag Tag, cut Cut>
inline constexpr std::span<core_step const> steps_of =
    std::define_static_array(write_program<Tag, Cut>());

} // namespace detail

} // namespace smd::cps

constexpr auto smd::cps::ends_instruction(core_step_kind kind) -> bool {
    return kind >= core_step_kind::perform;
}

constexpr auto smd::cps::detail::is_pure(cl::eval::builtin_op op) -> bool {
    using enum cl::eval::builtin_op;
    switch (op) {
    case gensym:
    case funcall:
    case apply:
    case signal:
    case error:
    case warn:
    case handler_bind:
    case make_condition:
    case typep:
    case restart_bind:
    case compute_restarts:
    case find_restart:
    case invoke_restart:
    case abort:
    case continue_:
    case muffle_warning:
    case store_value:
    case use_value:
    case cerror:
    case coerce:
    case equal:
    case restart_name:
    case floor:
    case ceiling:
    case truncate:
    case round:
    case values:
    case values_list:
    case decode_float:
    case integer_decode_float:
        return false;
    default:
        return !cl::eval::walks_list(op) && !cl::eval::reads_names(op) &&
               !cl::eval::prints(op) && !cl::eval::slot_read_by(op) &&
               !cl::eval::float_rounding_of(op);
    }
}

constexpr auto smd::cps::detail::can_signal(cl::eval::builtin_op op, int given)
    -> bool {
    using enum cl::eval::builtin_op;
    switch (op) {
    case null:
    case not_:
    case eq:
    case eql:
    case atom:
    case consp:
    case symbolp:
    case numberp:
    case integerp:
    case rationalp:
    case floatp: {
        auto const arity = cl::eval::arity_of(op);
        return given < arity.least || given > arity.most;
    }
    default:
        return true;
    }
}

template <smd::cps::cut Cut>
constexpr auto smd::cps::detail::is_serious(cl::eval::builtin_op op, int count)
    -> bool {
    return Cut == cut::signals && can_signal(op, count);
}

template <class Branch>
constexpr auto smd::cps::detail::callee_ordinal(Branch const &call) -> int {
    auto const *const tag = std::get_if<cl::core::core_invoke>(&call.tag);
    return tag != nullptr && tag->callee_last ? call.children.size() - 1 : 0;
}

template <class Tree>
constexpr auto
smd::cps::detail::applied_lambda(Tree const &tree,
                                 typename Tree::branch_type const &call)
    -> cl::core::core_lambda const * {
    if (!std::holds_alternative<cl::core::core_invoke>(call.tag) ||
        call.children.empty()) {
        return nullptr;
    }
    int const callee = call.children[callee_ordinal(call)];
    return tree.is_leaf(callee)
               ? nullptr
               : std::get_if<cl::core::core_lambda>(&tree.branch(callee).tag);
}

constexpr auto
smd::cps::detail::binds_simply(cl::core::core_lambda const &lambda) -> bool {
    using cl::core::parameter_kind;
    return lambda.optional_count == 0 && !lambda.has_key &&
           !lambda.rest.valid() && lambda.specials.empty() &&
           std::ranges::all_of(
               lambda.bindings, [](cl::core::lambda_parameter const &bound) {
                   return bound.kind == parameter_kind::auxiliary &&
                          bound.initializer >= 0;
               });
}

constexpr auto
smd::cps::detail::bound_count(cl::core::core_lambda const &lambda) -> int {
    return lambda.params.size() + lambda.bindings.size();
}

constexpr auto smd::cps::detail::bound_name(cl::core::core_lambda const &lambda,
                                            int position)
    -> cl::symbol::symbol_id {
    int const required = lambda.params.size();
    return position < required ? lambda.params[position]
                               : lambda.bindings[position - required].name;
}

template <class Symbols>
constexpr auto smd::cps::detail::called_builtin(Symbols const &symbols,
                                                cl::core::core_call tag)
    -> std::optional<cl::eval::builtin_op> {
    auto const slot = symbols.function(tag.callee);
    if (!slot) {
        return std::nullopt;
    }
    return std::get<cl::eval::builtin_op>(*slot);
}

constexpr auto
smd::cps::detail::literal_rational(cl::core::core_number const &leaf)
    -> std::optional<cl::eval::rational> {
    if (leaf.floating) {
        return std::nullopt;
    }
    return cl::eval::rational::parse(leaf.view(), leaf.radix);
}

template <smd::cps::cut Cut, smd::cps::core_capacity Capacity, class Layouts,
          class Branch>
constexpr auto
smd::cps::detail::lay_out(elaborated_program<Capacity> const &program,
                          Layouts const &done, Branch const &node) ->
    typename Layouts::value_type {
    typename Layouts::value_type made;
    auto const &children = node.children;
    int const count = children.size();
    // Puts the child at `ordinal` after what is laid out so far.
    auto const add = [&](int ordinal, int place) {
        auto const &child = done[children[ordinal]];
        made.children[ordinal] = {made.steps, place};
        made.steps += child.steps;
        made.width = std::max(made.width, place + child.width);
        made.serious = made.serious || child.serious;
    };
    auto const ordinals = std::views::iota(0, count);

    if (std::holds_alternative<cl::core::core_progn>(node.tag)) {
        std::ranges::for_each(ordinals, [&](int i) { add(i, 0); });
        made.steps += count == 0 ? 1 : 0;
        return made;
    }
    if (std::holds_alternative<cl::core::core_if>(node.tag)) {
        std::ranges::for_each(ordinals, [&](int i) {
            add(i, 0);
            // The branch after the test, and the jump after the first arm.
            made.steps += i < 2 ? 1 : 0;
        });
        made.steps += count < 3 ? 1 : 0;
        made.split =
            std::ranges::any_of(children | std::views::drop(1),
                                [&](int child) { return done[child].serious; });
        return made;
    }
    if (auto const *lambda = std::get_if<cl::core::core_lambda>(&node.tag)) {
        // The body is the last child, and its place is past every name.
        std::ranges::for_each(
            ordinals, [&](int i) { add(i, lambda->params.size() + i); });
        return made;
    }
    if (auto const *lambda = applied_lambda(program.tree, node)) {
        int const callee = callee_ordinal(node);
        std::ranges::for_each(ordinals, [&, place = 0](int i) mutable {
            if (i != callee) {
                add(i, place++);
            }
        });
        made.steps += count - 1 == lambda->params.size() ? 0 : 1;
        add(callee, 0);
        made.steps += bound_count(*lambda) == 0 ? 0 : 1;
        return made;
    }
    std::ranges::for_each(ordinals, [&](int i) { add(i, i); });
    ++made.steps;
    if (auto const *call = std::get_if<cl::core::core_call>(&node.tag)) {
        auto const op = called_builtin(program.symbols, *call);
        made.serious = made.serious || (op && is_serious<Cut>(*op, count));
    } else {
        made.serious = made.serious || Cut == cut::signals;
    }
    return made;
}

template <smd::cps::cut Cut, smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::lay_out_terms(elaborated_program<Capacity> const &program) {
    using layout = core_layout<cl::conformance::default_core_children>;
    return cl::foundation::fold_up<layout, Capacity.core_nodes>(
        program.tree.nodes(),
        [&](auto const &done, auto const &node) -> layout {
            if (auto const *leaf = std::get_if<cl::core::core_leaf>(&node)) {
                auto const *number = std::get_if<cl::core::core_number>(leaf);
                auto const exact =
                    number ? literal_rational(*number) : std::nullopt;
                // A ratio is its numerator divided by its denominator.
                return exact && !exact->is_integer()
                           ? layout{.steps = 3, .width = 2, .children = {}}
                           : layout{.steps = 1, .children = {}};
            }
            return lay_out<Cut>(program, done, std::get<1>(node));
        });
}

template <smd::cps::core_capacity Capacity, class Layouts>
constexpr auto
smd::cps::detail::place_terms(elaborated_program<Capacity> const &program,
                              Layouts const &layouts) {
    return cl::foundation::scan_down<core_placement>(
        program.tree,
        [&](auto const &tree, int index,
            core_placement const *parent) -> core_placement {
            if (parent == nullptr) {
                return {.reached = index == tree.root()};
            }
            auto const [above, ordinal] = tree.link(index);
            auto const &layout = layouts[above];
            auto const &slot = layout.children[ordinal];
            auto const &tag = tree.branch(above).tag;
            core_placement placed = *parent;
            placed.start += slot.start;
            placed.place += slot.place;
            if (std::holds_alternative<cl::core::core_if>(tag)) {
                placed.guarded =
                    parent->guarded || (ordinal > 0 && !layout.split);
            }
            if (auto const *lambda = std::get_if<cl::core::core_lambda>(&tag)) {
                placed.lambda = above;
                placed.visible = lambda->params.size() + ordinal;
            }
            return placed;
        });
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::unsupported_at(elaborated_program<Capacity> const &program,
                                 int index) -> std::string_view {
    auto const &tree = program.tree;
    if (tree.is_leaf(index)) {
        return std::holds_alternative<cl::core::core_function>(tree.leaf(index))
                   ? "function"
                   : "";
    }
    // The names of the tags in the order of `core_tag`; the ones that are
    // supported in every position have none.
    constexpr std::array<std::string_view,
                         std::variant_size_v<cl::core::core_tag>>
        names{"",
              "",
              "assign",
              "defvar",
              "",
              "",
              "",
              "lambda",
              "defun",
              "block",
              "return-from",
              "unwind-protect",
              "catch",
              "throw",
              "tagbody",
              ""};
    auto const &branch = tree.branch(index);
    if (auto const *call = std::get_if<cl::core::core_call>(&branch.tag)) {
        auto const op = called_builtin(program.symbols, *call);
        return op && !is_pure(*op) ? program.symbols.name(call->callee) : "";
    }
    if (auto const *call = std::get_if<cl::core::core_invoke>(&branch.tag)) {
        if (call->spread_values) {
            return "multiple-value-call";
        }
        auto const *lambda = applied_lambda(tree, branch);
        return lambda == nullptr        ? "computed function"
               : !binds_simply(*lambda) ? "lambda list"
                                        : "";
    }
    if (std::holds_alternative<cl::core::core_lambda>(branch.tag)) {
        int const above = tree.link(index).parent;
        return above >= 0 && applied_lambda(tree, tree.branch(above)) ==
                                 std::get_if<cl::core::core_lambda>(&branch.tag)
                   ? ""
                   : "lambda";
    }
    return names[branch.tag.index()];
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::first_unsupported(elaborated_program<Capacity> const &program)
    -> std::string_view {
    auto const places = detail::place_terms(
        program, detail::lay_out_terms<cut::suspensions>(program));
    auto nodes = std::views::iota(0, program.tree.size()) |
                 std::views::filter([&](int index) {
                     return places[index].reached &&
                            !detail::unsupported_at(program, index).empty();
                 });
    auto const first = std::ranges::min_element(nodes, {}, [&](int index) {
        // A parent comes after its children, and starts where its first one
        // does.
        return std::pair{places[index].start, -index};
    });
    return first == nodes.end() ? "" : detail::unsupported_at(program, *first);
}

template <class Tree, class Placements>
constexpr auto smd::cps::detail::find_variable(Tree const &tree,
                                               Placements const &places,
                                               core_placement const &where,
                                               cl::symbol::symbol_id id)
    -> std::optional<int> {
    struct state {
        int lambda;
        int visible;
        std::optional<int> found;
    };
    state current{where.lambda, where.visible, {}};
    // Outwards, one `lambda` at a time.
    (void)cl::foundation::trampoline(current, tree.size() + 1, [&](state &st) {
        if (st.lambda < 0) {
            return cl::foundation::step_status::done;
        }
        auto const &lambda =
            std::get<cl::core::core_lambda>(tree.branch(st.lambda).tag);
        auto const &around = places[st.lambda];
        // An `&aux` name can hide an earlier one, so the last is found.
        auto const positions =
            std::views::iota(0, st.visible) | std::views::reverse;
        auto const at = std::ranges::find_if(positions, [&](int position) {
            return bound_name(lambda, position) == id;
        });
        if (at != positions.end()) {
            st.found = around.place + *at;
            return cl::foundation::step_status::done;
        }
        st.lambda = around.lambda;
        st.visible = around.visible;
        return cl::foundation::step_status::running;
    });
    return current.found;
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::global_value(elaborated_program<Capacity> const &program,
                               cl::symbol::symbol_id id)
    -> std::optional<cl::eval::value> {
    if (auto const &held = program.symbols.value(id)) {
        return *held;
    }
    auto const name = program.symbols.name(id);
    if (auto const constant = cl::eval::detail::unbound_constant(name)) {
        return constant;
    }
    return cl::eval::print_variable_default(name, program.known);
}

consteval auto smd::cps::detail::signal_step(std::string_view message)
    -> core_step {
    return {.kind = core_step_kind::signal,
            .text = std::define_static_string(message)};
}

constexpr auto smd::cps::detail::load_step(cl::eval::value const &constant)
    -> core_step {
    using cl::eval::value_character;
    using cl::eval::value_double_float;
    using cl::eval::value_fixnum;
    using cl::eval::value_single_float;
    using cl::eval::value_symbol;
    return std::visit(
        []<class Held>(Held const &held) -> core_step {
            using enum core_step_kind;
            if constexpr (std::same_as<Held, value_fixnum>) {
                return {.kind = fixnum, .first = held.value};
            } else if constexpr (std::same_as<Held, value_character>) {
                return {.kind = character, .first = held.value};
            } else if constexpr (std::same_as<Held, value_symbol>) {
                return {.kind = symbol, .first = held.id.index()};
            } else if constexpr (std::same_as<Held, value_single_float>) {
                return {.kind = single_float,
                        .first = static_cast<int>(held.bits)};
            } else if constexpr (std::same_as<Held, value_double_float>) {
                return {.kind = double_float,
                        .first = static_cast<int>(held.low),
                        .second = static_cast<int>(held.high)};
            } else {
                std::unreachable();
            }
        },
        constant);
}

consteval auto smd::cps::detail::load_step(cl::eval::bignum const &number)
    -> core_step {
    if (auto const small = number.to_fixnum()) {
        return load_step(cl::eval::value{cl::eval::value_fixnum{*small}});
    }
    auto const digits = std::define_static_array(number.magnitude());
    return {.kind = core_step_kind::bignum,
            .first = static_cast<int>(digits.size()),
            .second = number.negative() ? 1 : 0,
            .digits = digits.data()};
}

consteval auto
smd::cps::detail::literal_steps(cl::core::core_number const &leaf)
    -> std::vector<core_step> {
    // The diagnostics are the ones the machine gives.
    if (leaf.floating) {
        auto const read = cl::eval::parse_float(leaf.view());
        return {read ? load_step(cl::eval::detail::float_value(*read))
                     : signal_step("float literal is too large")};
    }
    auto const exact = literal_rational(leaf);
    if (!exact) {
        return {signal_step("malformed rational literal")};
    }
    if (exact->is_integer()) {
        return {load_step(exact->numerator())};
    }
    auto denominator = load_step(exact->denominator());
    denominator.place = 1;
    return {load_step(exact->numerator()), denominator,
            core_step{.kind = core_step_kind::apply,
                      .op = cl::eval::builtin_op::divide,
                      .first = 2}};
}

template <smd::cps::cut Cut, smd::cps::core_capacity Capacity>
struct smd::cps::detail::step_writer {
    using tree_type = decltype(elaborated_program<Capacity>::tree);
    using branch_type = typename tree_type::branch_type;
    using layout_type = core_layout<cl::conformance::default_core_children>;

    elaborated_program<Capacity> const &program;
    cl::foundation::static_vector<core_placement, Capacity.core_nodes> const
        &places;
    std::vector<core_step> &steps; ///< Every step of the program.

    /// Puts @p step at @p at, for a term placed at @p where.
    consteval auto put(core_placement const &where, int at,
                       core_step step) const -> void {
        step.guarded = where.guarded;
        step.place += where.place;
        steps[static_cast<std::size_t>(at)] = step;
    }

    /// Puts the call of @p op, which is the last step of its term.
    consteval auto put_call(core_placement const &where, int at,
                            cl::eval::builtin_op op, int count) const -> void {
        put(where, at,
            {.kind = is_serious<Cut>(op, count) ? core_step_kind::perform
                                                : core_step_kind::apply,
             .op = op,
             .first = count});
    }

    consteval auto write(core_placement const &where,
                         cl::core::core_leaf const &leaf) const -> void {
        using cl::eval::value;
        if (auto const *number = std::get_if<cl::core::core_number>(&leaf)) {
            auto const loads = literal_steps(*number);
            std::ranges::for_each(
                loads, [&, at = where.start](core_step const &step) mutable {
                    put(where, at++, step);
                });
            return;
        }
        if (auto const *text = std::get_if<cl::core::core_string>(&leaf)) {
            put(where, where.start,
                {.kind = core_step_kind::string,
                 .first = text->length,
                 .text = std::define_static_string(text->view())});
            return;
        }
        if (auto const *name = std::get_if<cl::core::core_variable>(&leaf)) {
            auto const local =
                name->special
                    ? std::nullopt
                    : find_variable(program.tree, places, where, name->id);
            auto const global =
                local ? std::nullopt : global_value(program, name->id);
            put(where, where.start,
                local ? core_step{.kind = core_step_kind::copy, .first = *local}
                : global ? load_step(*global)
                         : signal_step("unbound variable"));
            return;
        }
        auto const constant = std::visit(
            [known = program.known]<class Leaf>(Leaf const &held) -> value {
                using cl::core::core_character;
                using cl::core::core_fixnum;
                using cl::core::core_keyword;
                using cl::core::core_nil;
                using cl::core::core_quoted_symbol;
                using cl::core::core_t;
                if constexpr (std::same_as<Leaf, core_fixnum>) {
                    return cl::eval::value_fixnum{held.value};
                } else if constexpr (std::same_as<Leaf, core_character>) {
                    return cl::eval::value_character{held.value};
                } else if constexpr (std::same_as<Leaf, core_keyword> ||
                                     std::same_as<Leaf, core_quoted_symbol>) {
                    return cl::eval::symbol_value(held.id);
                } else if constexpr (std::same_as<Leaf, core_nil>) {
                    return cl::eval::nil_value(known);
                } else if constexpr (std::same_as<Leaf, core_t>) {
                    return cl::eval::symbol_value(known.t);
                } else {
                    std::unreachable();
                }
            },
            leaf);
        put(where, where.start, load_step(constant));
    }

    consteval auto write(core_placement const &where, layout_type const &layout,
                         branch_type const &branch) const -> void {
        using cl::eval::builtin_op;
        int const end = where.start + layout.steps;
        int const count = branch.children.size();
        auto const nil = load_step(cl::eval::nil_value(program.known));
        if (std::holds_alternative<cl::core::core_progn>(branch.tag)) {
            if (count == 0) {
                put(where, where.start, nil);
            }
        } else if (std::holds_alternative<cl::core::core_if>(branch.tag)) {
            int const arm = where.start + layout.children[1].start;
            int const other =
                count > 2 ? where.start + layout.children[2].start : end - 1;
            put(where, arm - 1,
                {.kind = layout.split ? core_step_kind::branch
                                      : core_step_kind::skip_if_nil,
                 .target = other});
            core_placement inside = where;
            inside.guarded = where.guarded || !layout.split;
            put(inside, other - 1,
                {.kind =
                     layout.split ? core_step_kind::jump : core_step_kind::skip,
                 .target = end});
            if (count < 3) {
                put(inside, other, nil);
            }
        } else if (auto const *lambda = applied_lambda(program.tree, branch)) {
            if (count - 1 != lambda->params.size()) {
                int const body = layout.children[callee_ordinal(branch)].start;
                put(where, where.start + body - 1,
                    signal_step("wrong number of arguments"));
            }
            if (int const bound = bound_count(*lambda); bound != 0) {
                put(where, end - 1,
                    {.kind = core_step_kind::copy,
                     .first = where.place + bound});
            }
        } else if (auto const *call =
                       std::get_if<cl::core::core_call>(&branch.tag)) {
            if (auto const op = called_builtin(program.symbols, *call)) {
                put_call(where, end - 1, *op, count);
            } else {
                put(where, end - 1, signal_step("undefined function"));
            }
        } else if (std::holds_alternative<cl::core::core_cons>(branch.tag)) {
            put_call(where, end - 1, builtin_op::cons, count);
        } else if (std::holds_alternative<cl::core::core_vector>(branch.tag)) {
            put_call(where, end - 1, builtin_op::vector_, count);
        }
    }
};

template <smd::cps::cut Cut, smd::cps::core_capacity Capacity>
consteval auto
smd::cps::detail::write_steps(elaborated_program<Capacity> const &program)
    -> std::vector<core_step> {
    auto const layouts = lay_out_terms<Cut>(program);
    auto const places = place_terms(program, layouts);
    int const root = program.tree.root();
    std::vector<core_step> steps(static_cast<std::size_t>(layouts[root].steps) +
                                 1);
    step_writer<Cut, Capacity> const writer{program, places, steps};
    std::ranges::for_each(
        std::views::zip(program.tree.nodes(), layouts, places),
        [&](auto const &entry) consteval {
            auto const &[node, layout, where] = entry;
            if (!where.reached) {
                return;
            }
            if (auto const *leaf = std::get_if<cl::core::core_leaf>(&node)) {
                writer.write(where, *leaf);
            } else {
                writer.write(where, layout, std::get<1>(node));
            }
        });
    // The frame's width travels in the step that ends the program.
    steps.back() = {.kind = core_step_kind::finish,
                    .first = layouts[root].width};
    return steps;
}

template <smd::cps::program_tag Tag, smd::cps::cut Cut>
consteval auto smd::cps::detail::write_program() -> std::vector<core_step> {
    // Copied, because under `-fsanitize=undefined` GCC does not accept the
    // null test that `std::get_if` makes of the address of a static object.
    auto const program = elaborated_of<Tag>;
    return write_steps<Cut>(program);
}

template <smd::cps::program_tag Tag, smd::cps::cut Cut>
consteval auto smd::cps::make_core_plan() {
    constexpr auto source = detail::steps_of<Tag, Cut>;
    constexpr int count = static_cast<int>(source.size());
    core_plan<count> plan{};
    std::copy(source.begin(), source.end(), plan.steps.begin());
    plan.width = plan.steps.back().first;
    plan.known = elaborated_of<Tag>.known;

    // An instruction begins at the start, after the end of another, and
    // wherever control can go.
    std::vector<int> begins(static_cast<std::size_t>(count) + 1);
    begins[0] = 1;
    std::for_each(plan.steps.begin(), plan.steps.end(),
                  [&, at = 0](core_step const &step) mutable {
                      ++at;
                      if (ends_instruction(step.kind)) {
                          begins[at] = 1;
                          begins[step.target] = 1;
                      }
                  });
    // The instruction that each step belongs to.
    std::vector<int> owners(begins.size());
    std::partial_sum(begins.begin(), begins.end(), owners.begin());
    std::for_each(owners.begin(), owners.end(), [](int &owner) { --owner; });

    std::for_each(plan.steps.begin(), plan.steps.end(),
                  [&, at = 0](core_step const &step) mutable {
                      auto &made = plan.instructions[owners[at]];
                      if (begins[at] != 0) {
                          made.first = at;
                      }
                      if (ends_instruction(step.kind)) {
                          bool const moves = step.kind == core_step_kind::jump;
                          made.end = step.kind;
                          made.last = at;
                          made.next = owners[moves ? step.target : at + 1];
                          made.when_nil = owners[step.target];
                      } else {
                          ++made.count;
                          if (begins[at + 1] != 0) {
                              made.end = core_step_kind::jump;
                              made.next = owners[at + 1];
                          }
                      }
                      ++at;
                  });
    plan.instruction_count = owners[count - 1] + 1;
    return plan;
}

#endif
