// src/smd/cps/linear_plan.test.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/linear_plan.hpp>
#include <smd/cps/linear_plan.hpp> // test 2nd include OK

#include <smd/cps/operation.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <ranges>
#include <string>

using smd::cps::linear_instruction;
using smd::cps::linear_plan_of;
using smd::cps::operation;
using smd::cps::program_tag;
using smd::cps::step_block;
using smd::cps::trivial_kind;
using smd::cps::trivial_step;

namespace {

struct all_trivial {
    static constexpr auto operator()() -> char const * {
        return "(+ (* x x) (- 10 3))";
    }
};

// `(* x x)` is wanted by the last instruction, so it is evaluated there and
// not before the `!` that follows it in the source.
struct cut_once {
    static constexpr auto operator()() -> char const * {
        return "(+ (* x x) (! (- 10 3)))";
    }
};

// Two results wait while the third operand runs, and then all are consumed.
struct needs_three_slots {
    static constexpr auto operator()() -> char const * {
        return "(! (+ (! 1) (- (! 2) (! (! 3)))))";
    }
};

// A sum of 101 ones, nested to the left: 201 nodes.
struct long_sum {
    static constexpr auto operator()() -> std::string {
        std::string text;
        for (int term = 0; term != 100; ++term) {
            text += "(+ ";
        }
        text += "1";
        for (int term = 0; term != 100; ++term) {
            text += " 1)";
        }
        return text;
    }
};

struct built_text {
    static constexpr auto operator()() -> std::string {
        return std::string(20, ' ') + "7";
    }
};

struct with_state {
    int state;
    constexpr auto operator()() const -> char const * { return "1"; }
};

/// Whether the instruction at @p index of @p plan has the steps @p expected.
constexpr auto steps_are(auto const &plan, int index, auto const &expected)
    -> bool {
    return std::ranges::equal(plan.instructions[index].blocks() |
                                  std::views::transform(&step_block::steps) |
                                  std::views::join,
                              expected);
}

constexpr auto slots_are(auto const &plan, auto const &expected) -> bool {
    return std::ranges::equal(plan.instructions, expected, {},
                              &linear_instruction::result_slot);
}

} // namespace

TEST_CASE("LinearPlanTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("LinearPlanTest - TagIsAnEmptyTypeThatGivesText") {
    static_assert(program_tag<all_trivial>);
    static_assert(program_tag<built_text>);
    static_assert(program_tag<decltype([] { return "x"; })>);
    static_assert(!program_tag<with_state>);
    static_assert(!program_tag<int>);
    static_assert(linear_plan_of<built_text>.instructions.size() == 1);
    SUCCEED();
}

TEST_CASE("LinearPlanTest - TrivialProgramIsOneInstruction") {
    static constexpr auto const &plan = linear_plan_of<all_trivial>;
    static constexpr std::array<trivial_step, 7> expected{{
        {trivial_kind::variable, {}, 0, 0},
        {trivial_kind::variable, {}, 0, 1},
        {trivial_kind::apply, operation::multiply, 0, 0},
        {trivial_kind::literal, {}, 10, 1},
        {trivial_kind::literal, {}, 3, 2},
        {trivial_kind::apply, operation::subtract, 0, 1},
        {trivial_kind::apply, operation::add, 0, 0},
    }};
    static_assert(plan.instructions.size() == 1);
    static_assert(steps_are(plan, 0, expected));
    static_assert(plan.scratch_count == 3);
    static_assert(plan.slot_count == 0);
    static_assert(plan.reads_x);

    CHECK(steps_are(plan, 0, expected));
}

TEST_CASE("LinearPlanTest - SeriousTermCutsTheProgram") {
    static constexpr auto const &plan = linear_plan_of<cut_once>;
    static constexpr std::array<trivial_step, 3> operand{{
        {trivial_kind::literal, {}, 10, 0},
        {trivial_kind::literal, {}, 3, 1},
        {trivial_kind::apply, operation::subtract, 0, 0},
    }};
    static constexpr std::array<trivial_step, 5> rest{{
        {trivial_kind::variable, {}, 0, 0},
        {trivial_kind::variable, {}, 0, 1},
        {trivial_kind::apply, operation::multiply, 0, 0},
        {trivial_kind::result, {}, 0, 1},
        {trivial_kind::apply, operation::add, 0, 0},
    }};
    static_assert(plan.instructions.size() == 2);
    static_assert(steps_are(plan, 0, operand));
    static_assert(steps_are(plan, 1, rest));
    static_assert(slots_are(plan, std::array{0, -1}));

    CHECK(steps_are(plan, 0, operand));
    CHECK(steps_are(plan, 1, rest));
}

TEST_CASE("LinearPlanTest - ResultSlotsAreReused") {
    static constexpr auto const &plan = linear_plan_of<needs_three_slots>;
    static_assert(plan.slot_count == 3);
    static_assert(slots_are(plan, std::array{0, 1, 2, 2, 0, -1}));
    static_assert(!plan.reads_x);

    CHECK(slots_are(plan, std::array{0, 1, 2, 2, 0, -1}));
}

TEST_CASE("LinearPlanTest - LongTermIsStoredInBlocks") {
    static constexpr auto const &instruction =
        linear_plan_of<long_sum>.instructions[0];
    static constexpr auto sizes = std::views::transform(&step_block::count);
    static constexpr int limit = step_block::limit;
    static_assert(
        std::ranges::equal(instruction.blocks() | sizes,
                           std::array{limit, limit, limit, 201 - 3 * limit}));
    CHECK(std::ranges::equal(instruction.blocks() | sizes,
                             std::array{limit, limit, limit, 201 - 3 * limit}));
}
