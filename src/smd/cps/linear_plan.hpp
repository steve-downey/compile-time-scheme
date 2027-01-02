// src/smd/cps/linear_plan.hpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_LINEAR_PLAN_HPP
#define SRC_SMD_CPS_LINEAR_PLAN_HPP

#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/foundation/topo_fold.hpp>
#include <smd/cps/compile_program.hpp>
#include <smd/cps/expression.hpp>
#include <smd/cps/operation.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <functional>
#include <meta>
#include <numeric>
#include <span>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

/// The flat form of a toy program that <smd/cps/linear_program.hpp> turns
/// into code.
///
/// A program is cut at its serious terms. Each serious term, and the program
/// as a whole, is one instruction: evaluate a trivial term, then hand its
/// value on. What an instruction evaluates is a maximal trivial subterm,
/// whose leaves are literals, the free variable and the results of earlier
/// serious terms, and it is held here in postfix order.
namespace smd::cps {

/// What one postfix step does.
enum class trivial_kind : unsigned char {
    literal,  ///< Load the constant @c operand.
    variable, ///< Load the free variable.
    result,   ///< Load result slot @c operand.
    apply     ///< Combine this scratch place and the next with @c op.
};

/// One postfix step of a trivial term, writing scratch place @c place.
struct trivial_step {
    trivial_kind kind{}; ///< What to do.
    operation op{};      ///< The operation, for @c apply.
    int operand{};       ///< The constant or the slot, for a load.
    int place{};         ///< Where the value goes.
    // HIDDEN FRIEND
    friend constexpr auto operator==(trivial_step, trivial_step)
        -> bool = default;
};

/// Some consecutive steps, in static storage of their own.
///
/// Reading one element of a constexpr array through a pointer takes GCC time
/// in proportion to the whole array. In GCC 16 that is an ordinary read, and
/// in GCC 17 it is a `template for`. So no array that is read that way may
/// grow with the program, and a long term is stored as many short blocks.
struct step_block {
    trivial_step const *first{}; ///< The first step.
    int count{};                 ///< How many there are, at most @c limit.

    /// The most steps in one block.
    static constexpr int limit = 64;

    /// The steps.
    [[nodiscard]] constexpr auto steps() const -> std::span<trivial_step const>;
};

/// Evaluate a trivial term and complete with its value.
struct linear_instruction {
    step_block const *first_block{}; ///< Its steps, in blocks.
    int block_count{};               ///< How many blocks.
    int result_slot{};               ///< Where its value goes; -1 at the end.
    bool reads_x{};                  ///< Whether it uses the free variable.

    /// The blocks.
    [[nodiscard]] constexpr auto blocks() const -> std::span<step_block const>;
};

/// A whole program, in execution order.
///
/// The instructions are a member array, which GCC indexes in constant time,
/// and not a span; see @ref step_block.
template <int InstructionCount>
struct linear_plan {
    std::array<linear_instruction, InstructionCount> instructions{};
    int slot_count{};    ///< Results live at one time, at most.
    int scratch_count{}; ///< Places the widest trivial term needs.
    bool reads_x{};      ///< Whether the free variable occurs.
};

/// A type that stands for a program and is named instead of it.
///
/// Calling it gives the source text, as anything a `std::string_view` can
/// be made from. The type's own name appears in every symbol of the compiled
/// program, so it should be short: a declared struct, or a closure type.
template <class Tag>
concept program_tag = std::is_empty_v<Tag> && std::default_initializable<Tag> &&
                      requires(Tag tag) {
                          { tag() } -> std::convertible_to<std::string_view>;
                      };

/// Plans the program @p Tag stands for.
/// @throws compile_error if its source is malformed.
template <program_tag Tag>
[[nodiscard]] consteval auto make_linear_plan();

/// The plan of the program @p Tag stands for. Every use shares this one
/// evaluation of the parser and the planner.
template <program_tag Tag>
inline constexpr auto linear_plan_of = make_linear_plan<Tag>();

namespace detail {

/// What a node's subterm needs, synthesized from its children.
struct demand {
    int live{};     ///< Results left for later instructions to read.
    int performs{}; ///< `!` nodes up to and including this one.
};

/// Where a node's value is wanted, inherited from its parent.
struct placement {
    int instruction{}; ///< The instruction that evaluates it.
    int place{};       ///< Its scratch place there.
    int slot{};        ///< The first result slot free when it is reached.
};

/// Whether @p node is a `!`.
template <class Node>
[[nodiscard]] constexpr auto is_perform(Node const &node) -> bool;

/// Finds every node's demand. A `!` consumes the results its operand left and
/// leaves one.
template <int Capacity>
[[nodiscard]] constexpr auto find_demands(expression<Capacity> const &tree)
    -> cl::foundation::static_vector<demand, Capacity>;

/// Gives every node its instruction, scratch place and slot.
template <int Capacity>
[[nodiscard]] constexpr auto place_nodes(expression<Capacity> const &tree)
    -> cl::foundation::static_vector<placement, Capacity>;

/// A step and the instruction it belongs to.
struct owned_step {
    int instruction{};
    trivial_step step{};
};

/// The step that produces a node's value inside the instruction that wants
/// it.
[[nodiscard]] constexpr auto as_step(term const &leaf, placement where)
    -> trivial_step;
[[nodiscard]] constexpr auto as_step(form const &head, placement where)
    -> trivial_step;

/// Parses the program @p Tag stands for.
template <program_tag Tag>
[[nodiscard]] consteval auto parse_program();

/// The tree of the program @p Tag stands for. It and @ref placements_of are
/// variables of their own, because `-fconstexpr-ops-limit` applies to each
/// constant expression separately.
///
/// Copy it to a local before reading it. Under `-fsanitize=undefined` GCC
/// does not accept a null test of the address of a static object in a
/// constant expression, and `std::get_if` makes one.
template <program_tag Tag>
inline constexpr auto tree_of = parse_program<Tag>();

/// Places the nodes of @ref tree_of.
template <program_tag Tag>
[[nodiscard]] consteval auto place_program();

/// The placement of every node of @ref tree_of.
template <program_tag Tag>
inline constexpr auto placements_of = place_program<Tag>();

/// Puts @p steps in static storage as blocks.
[[nodiscard]] consteval auto store_blocks(std::span<trivial_step const> steps)
    -> std::span<step_block const>;

/// The steps of a placed tree, each with its instruction, in postfix order.
template <int Capacity>
[[nodiscard]] constexpr auto
list_steps(expression<Capacity> const &tree,
           cl::foundation::static_vector<placement, Capacity> const &places)
    -> std::vector<owned_step>;

} // namespace detail

} // namespace smd::cps

constexpr auto smd::cps::step_block::steps() const
    -> std::span<trivial_step const> {
    return {first, static_cast<std::size_t>(count)};
}

constexpr auto smd::cps::linear_instruction::blocks() const
    -> std::span<step_block const> {
    return {first_block, static_cast<std::size_t>(block_count)};
}

template <class Node>
constexpr auto smd::cps::detail::is_perform(Node const &node) -> bool {
    auto const *const branch = std::get_if<1>(&node);
    return branch != nullptr &&
           std::holds_alternative<perform_form>(branch->tag);
}

template <int Capacity>
constexpr auto smd::cps::detail::find_demands(expression<Capacity> const &tree)
    -> cl::foundation::static_vector<demand, Capacity> {
    return cl::foundation::fold_up<demand, Capacity>(
        tree.nodes(), [](auto const &done, auto const &node) -> demand {
            int const before =
                done.empty() ? 0 : done[done.size() - 1].performs;
            auto const *const branch = std::get_if<1>(&node);
            if (branch == nullptr) {
                return {0, before};
            }
            if (is_perform(node)) {
                return {1, before + 1};
            }
            return {done[branch->children[0]].live +
                        done[branch->children[1]].live,
                    before};
        });
}

template <int Capacity>
constexpr auto smd::cps::detail::place_nodes(expression<Capacity> const &tree)
    -> cl::foundation::static_vector<placement, Capacity> {
    auto const demands = find_demands(tree);
    return cl::foundation::scan_down<placement>(
        tree, [&](auto const &whole, int index, placement const *parent) {
            if (parent == nullptr) {
                return placement{demands[index].performs, 0, 0};
            }
            auto const [above, ordinal] = whole.link(index);
            if (is_perform(whole.node(above))) {
                return placement{demands[above].performs - 1, 0, parent->slot};
            }
            if (ordinal == 0) {
                return *parent;
            }
            int const sibling = whole.branch(above).children[0];
            return placement{parent->instruction, parent->place + 1,
                             parent->slot + demands[sibling].live};
        });
}

constexpr auto smd::cps::detail::as_step(term const &leaf, placement where)
    -> trivial_step {
    if (auto const *number = std::get_if<literal_term>(&leaf)) {
        return {trivial_kind::literal, {}, number->value, where.place};
    }
    return {trivial_kind::variable, {}, 0, where.place};
}

constexpr auto smd::cps::detail::as_step(form const &head, placement where)
    -> trivial_step {
    if (auto const *op = std::get_if<operation>(&head)) {
        return {trivial_kind::apply, *op, 0, where.place};
    }
    return {trivial_kind::result, {}, where.slot, where.place};
}

template <int Capacity>
constexpr auto smd::cps::detail::list_steps(
    expression<Capacity> const &tree,
    cl::foundation::static_vector<placement, Capacity> const &places)
    -> std::vector<owned_step> {
    auto const nodes = tree.nodes();
    std::vector<owned_step> owned(nodes.size());
    std::transform(nodes.begin(), nodes.end(), places.begin(), owned.begin(),
                   [](auto const &node, placement const &where) -> owned_step {
                       auto const *const leaf = std::get_if<term>(&node);
                       return {where.instruction,
                               leaf != nullptr
                                   ? as_step(*leaf, where)
                                   : as_step(std::get<1>(node).tag, where)};
                   });
    return owned;
}

consteval auto
smd::cps::detail::store_blocks(std::span<trivial_step const> steps)
    -> std::span<step_block const> {
    constexpr std::size_t limit = step_block::limit;
    std::vector<step_block> blocks((steps.size() + limit - 1) / limit);
    std::generate(blocks.begin(), blocks.end(), [&] {
        auto const taken = steps.first(std::min(limit, steps.size()));
        steps = steps.subspan(taken.size());
        return step_block{std::define_static_array(taken).data(),
                          static_cast<int>(taken.size())};
    });
    return std::define_static_array(blocks);
}

template <smd::cps::program_tag Tag>
consteval auto smd::cps::detail::parse_program() {
    constexpr int capacity = std::max(1, count_nodes(Tag{}()));
    auto const parsed = parse_expression<capacity>(Tag{}());
    if (!parsed.has_value()) {
        throw compile_error{parsed.error()};
    }
    return parsed.value();
}

template <smd::cps::program_tag Tag>
consteval auto smd::cps::detail::place_program() {
    auto const tree = tree_of<Tag>;
    return place_nodes(tree);
}

template <smd::cps::program_tag Tag>
consteval auto smd::cps::make_linear_plan() {
    // The algorithms are the ones in `std` and not in `std::ranges`, whose
    // calls through `std::invoke` cost several times as much against
    // `-fconstexpr-ops-limit`.
    constexpr int count =
        detail::placements_of<Tag>[detail::tree_of<Tag>.root()].instruction + 1;
    auto const tree = detail::tree_of<Tag>;
    auto const owned = detail::list_steps(tree, detail::placements_of<Tag>);

    // Where each instruction's steps begin once they are sorted, and one more
    // entry for where the last ones end.
    std::vector<int> bounds(static_cast<std::size_t>(count) + 1);
    std::for_each(owned.begin(), owned.end(),
                  [&](detail::owned_step const &entry) {
                      ++bounds[entry.instruction + 1];
                  });
    std::partial_sum(bounds.begin(), bounds.end(), bounds.begin());

    // The parser adds nodes in postfix order, operands left to right. So the
    // `!` nodes come in the order of their instructions, and appending each
    // step to its own instruction leaves every instruction in postfix order.
    linear_plan<count> plan{};
    std::vector<trivial_step> steps(owned.size());
    std::for_each(
        owned.begin(), owned.end(),
        [&, next = bounds,
         performed = 0](detail::owned_step const &entry) mutable {
            auto const &[instruction, step] = entry;
            steps[next[instruction]++] = step;
            plan.scratch_count = std::max(plan.scratch_count, step.place + 1);
            if (step.kind == trivial_kind::result) {
                plan.instructions[performed++].result_slot = step.operand;
                plan.slot_count = std::max(plan.slot_count, step.operand + 1);
            }
            if (step.kind == trivial_kind::variable) {
                plan.instructions[instruction].reads_x = true;
                plan.reads_x = true;
            }
        });
    plan.instructions.back().result_slot = -1;

    std::for_each(
        plan.instructions.begin(), plan.instructions.end(),
        [&, bound = bounds.begin()](linear_instruction &instruction) mutable {
            int const first = *bound++;
            auto const blocks = detail::store_blocks(
                std::span<trivial_step const>{steps}.subspan(first,
                                                             *bound - first));
            instruction.first_block = blocks.data();
            instruction.block_count = static_cast<int>(blocks.size());
        });
    return plan;
}

#endif
