// src/smd/cps/core_plan.test.cpp                                      -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_plan.hpp> // test 2nd include OK

#include <smd/cl/eval/builtin.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <ranges>
#include <string_view>

using smd::cl::eval::builtin_op;
using smd::cps::core_plan_of;
using smd::cps::core_step;
using smd::cps::core_step_kind;
using smd::cps::cut;
using enum smd::cps::core_step_kind;

namespace {

/// `x` is read before the call after it, into a place of its own.
struct reads_in_order {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 1)) (+ x (car 2)))";
    }
};

struct chooses {
    static constexpr auto operator()() -> char const * {
        return "(if t (car 1) 2)";
    }
};

struct chooses_constants {
    static constexpr auto operator()() -> char const * {
        return "(+ (if t 1 2) 3)";
    }
};

struct calls_nothing {
    static constexpr auto operator()() -> char const * {
        return "(no-such-function 1)";
    }
};

template <class Plan>
constexpr auto kinds_are(Plan const &plan,
                         std::initializer_list<core_step_kind> expected)
    -> bool {
    return std::ranges::equal(plan.steps, expected, {}, &core_step::kind);
}

template <class Tag>
consteval auto unsupported() -> std::string_view {
    auto const program = smd::cps::elaborated_of<Tag>;
    return std::define_static_string(smd::cps::first_unsupported(program));
}

} // namespace

TEST_CASE("CorePlanTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CorePlanTest - AVariableIsCopiedWhereItIsRead") {
    static constexpr auto const &plan =
        core_plan_of<reads_in_order, cut::suspensions>;
    static_assert(
        kinds_are(plan, {fixnum, copy, fixnum, apply, apply, copy, finish}));
    // The binding is place 0, the arguments of `+` are places 1 and 2.
    static_assert(plan.steps[1].first == 0 && plan.steps[1].place == 1);
    static_assert(plan.steps[3].op == builtin_op::car &&
                  plan.steps[3].place == 2);
    static_assert(plan.width == 3);
    static_assert(plan.instruction_count == 1);
    CHECK(plan.width == 3);
}

TEST_CASE("CorePlanTest - ASignalingCallEndsAnInstruction") {
    static constexpr auto const &plan =
        core_plan_of<reads_in_order, cut::signals>;
    static_assert(kinds_are(
        plan, {fixnum, copy, fixnum, perform, perform, copy, finish}));
    static_assert(plan.instruction_count == 3);
    static_assert(plan.instructions[0].count == 3);
    static_assert(plan.instructions[0].end == perform);
    CHECK(plan.instruction_count == 3);
}

TEST_CASE("CorePlanTest - AConditionalSplitsOnlyAroundASeriousArm") {
    static constexpr auto const &direct =
        core_plan_of<chooses, cut::suspensions>;
    static_assert(kinds_are(
        direct, {symbol, skip_if_nil, fixnum, apply, skip, fixnum, finish}));
    static_assert(direct.instruction_count == 1);
    static_assert(direct.steps[1].target == 5 && direct.steps[4].target == 6);
    static_assert(!direct.steps[1].guarded && direct.steps[2].guarded);

    static constexpr auto const &split = core_plan_of<chooses, cut::signals>;
    static_assert(kinds_are(
        split, {symbol, branch, fixnum, perform, jump, fixnum, finish}));
    static_assert(split.instructions[0].next == 1);
    static_assert(split.instructions[0].when_nil == 3);

    static constexpr auto const &constants =
        core_plan_of<chooses_constants, cut::signals>;
    static_assert(constants.instruction_count == 2);
    CHECK(split.instruction_count == 5);
}

TEST_CASE("CorePlanTest - AnUndefinedFunctionIsASignal") {
    static constexpr auto const &plan =
        core_plan_of<calls_nothing, cut::suspensions>;
    static_assert(kinds_are(plan, {fixnum, signal, finish}));
    CHECK(std::string_view{plan.steps[1].text} == "undefined function");
}

TEST_CASE("CorePlanTest - NamesTheFirstUnsupportedForm") {
    struct assigns {
        static constexpr auto operator()() -> char const * {
            return "(let ((x 1)) (progn (setq x (funcall #'car nil)) x))";
        }
    };
    struct calls {
        static constexpr auto operator()() -> char const * {
            return "(+ (floor 7 2) (block a 1))";
        }
    };
    static_assert(unsupported<reads_in_order>().empty());
    static_assert(unsupported<assigns>() == "assign");
    static_assert(unsupported<calls>() == "FLOOR");
    SUCCEED();
}
