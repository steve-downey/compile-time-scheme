// src/smd/cps/cps_code.test.cpp -*-C++-*- SPDX-License-Identifier: Apache-2.0
// WITH LLVM-exception

#include <smd/cps/cps_code.hpp>
#include <smd/cps/cps_code.hpp> // test 2nd include OK

#include <smd/cl/eval/builtin.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/cps_form.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <initializer_list>
#include <vector>

using smd::cl::eval::builtin_op;
using smd::cps::core_plan_of;
using smd::cps::core_step;
using smd::cps::core_step_kind;
using smd::cps::cps_end;
using smd::cps::cps_expression_kind;
using smd::cps::cps_return;
using smd::cps::cut;
using smd::cps::from_form;
using enum smd::cps::core_step_kind;

namespace {

/// k0: perform (EVENP 4) k1; k1(v0): if v0 k2 k3;
/// k2: perform (* 4 10) k4; k3: perform (CAR 4) k4;
/// k4(v1): perform (+ v1 1) return
struct joins {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 4)) (+ (if (evenp x) (* x 10) (car x)) 1))";
    }
};

/// Each result is used once, by the next term.
struct chain {
    static constexpr auto operator()() -> char const * {
        return "(1+ (1+ (1+ (1+ (1+ 0)))))";
    }
};

/// k0: perform (1+ 1) k1; k1(v0): perform (1+ v0) k2;
/// k2(v1): perform (+ v0 v1) return
struct reads_twice {
    static constexpr auto operator()() -> char const * {
        return "(let ((x (1+ 1))) (+ x (1+ x)))";
    }
};

/// k0: perform (1+ 1) k1; k1(v0): perform (1+ 2) k2;
/// k2(v1): perform (- v1 v0) return
struct swaps {
    static constexpr auto operator()() -> char const * {
        return "(let ((x (1+ 1)) (y (1+ 2))) (- y x))";
    }
};

/// The same, with a chain of terms after it.
struct swaps_and_goes_on {
    static constexpr auto operator()() -> char const * {
        return "(1+ (1+ (1+ (let ((x (1+ 1)) (y (1+ 2))) (- y x)))))";
    }
};

/// k0: v0 = 7; k1 v0. k1(v1): if v1 k2 k3, both in its scope.
/// k2: k1 <name>, which goes round again. k3: return <name>.
/// The conversion does not make a loop yet.
constexpr auto make_loop(int name) -> smd::cps::cps_form {
    auto const use = [](int n) {
        return smd::cps::cps_expression{.kind = cps_expression_kind::name,
                                        .first = n};
    };
    return {
        .expressions = {{.kind = cps_expression_kind::fixnum, .first = 7},
                        use(0),
                        use(1),
                        use(name)},
        .bindings = {{.name = 0, .expression = 0}},
        .continuations =
            {{.binding_count = 1,
              .operand_end = 2,
              .operand_count = 1,
              .target = 1},
             {.first_parameter = 1,
              .parameter_count = 1,
              .scope = 0,
              .end = cps_end::branch,
              .operand_end = 3,
              .operand_count = 1,
              .target = 2,
              .when_nil = 3},
             {.scope = 1, .operand_end = 4, .operand_count = 1, .target = 1},
             {.scope = 1, .operand_end = 4, .operand_count = 1}},
        .names = 2};
}

/// One block: return (+ (if (CAR NIL) 1 2) 3)
struct chooses {
    static constexpr auto operator()() -> char const * {
        return "(+ (if (car nil) 1 2) 3)";
    }
};

/// One block: return (let (v0 (CAR NIL)) (LIST v0 v0))
struct binds {
    static constexpr auto operator()() -> char const * {
        return "(let ((x (car nil))) (list x x))";
    }
};

template <class Code>
constexpr auto kinds_are(Code const &code,
                         std::initializer_list<core_step_kind> expected)
    -> bool {
    return std::ranges::equal(code.steps, expected, {}, &core_step::kind);
}

} // namespace

TEST_CASE("CpsCodeTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CpsCodeTest - ABlockForEachContinuation") {
    static constexpr auto const &code =
        core_plan_of<from_form<joins>, cut::signals>;
    static_assert(code.blocks.size() == 5);
    static_assert(code.blocks[0].end == cps_end::perform &&
                  code.blocks[0].target == 1);
    static_assert(code.blocks[1].end == cps_end::branch &&
                  code.blocks[1].count == 0);
    static_assert(code.blocks[4].target == cps_return);
    CHECK(kinds_are(code, {fixnum, perform, fixnum, fixnum, perform, fixnum,
                           perform, fixnum, perform}));
}

TEST_CASE("CpsCodeTest - AResultIsComputedWhereItsContinuationReadsIt") {
    static constexpr auto const &code =
        core_plan_of<from_form<joins>, cut::signals>;
    // `EVENP` leaves its result in the place of `v0`, and both arms leave
    // theirs in the place of `v1`, so nothing is copied.
    static_assert(code.blocks[0].place == code.blocks[1].parameter);
    static_assert(code.blocks[2].place == code.blocks[4].parameter);
    static_assert(code.blocks[3].place == code.blocks[4].parameter);
    CHECK(code.blocks[4].parameter == 0);
}

TEST_CASE("CpsCodeTest - APlaceIsUsedAgainWhenItsNameIsNotLive") {
    // The frame does not grow with the length of a program.
    static_assert(core_plan_of<from_form<chain>, cut::signals>.width == 1);
    static_assert(core_plan_of<from_form<joins>, cut::signals>.width == 2);
    // `v0` is live until the last term, and is not overwritten before it.
    static constexpr auto const &code =
        core_plan_of<from_form<reads_twice>, cut::signals>;
    static_assert(code.blocks[1].parameter == 0 && code.blocks[1].place == 1);
    static_assert(code.blocks[2].parameter == 1 && code.blocks[2].place == 0);
    static_assert(kinds_are(code, {fixnum, perform, copy, perform, perform}));
    CHECK(code.width == 2);
}

TEST_CASE("CpsCodeTest - OperandsInAnotherOrderAreNotOverwritten") {
    // (- v1 v0) cannot begin where `v0` is.
    static constexpr auto const &code =
        core_plan_of<from_form<swaps>, cut::signals>;
    static_assert(code.blocks[2].place == 2);
    static_assert(kinds_are(
        code, {fixnum, perform, fixnum, perform, copy, copy, perform}));
    CHECK(code.width == 4);
}

TEST_CASE("CpsCodeTest - AResultLeftHighDoesNotRaiseWhatFollows") {
    // `(- y x)` is computed above both names, and its result is moved down.
    static constexpr auto const &code =
        core_plan_of<from_form<swaps_and_goes_on>, cut::signals>;
    static_assert(code.blocks[2].place == 2 && code.blocks[3].parameter == 0);
    static_assert(code.width == 4);
    CHECK(code.blocks[5].place == 0);
}

TEST_CASE("CpsCodeTest - ANameIsLiveWhereItCanStillBeUsed") {
    using names = std::vector<std::vector<int>>;
    static_assert(live_names(make_loop(0)) == names{{}, {0}, {0}, {0}});
    CHECK(live_names(make_loop(0)) == names{{}, {0}, {0}, {0}});
    // The parameter of the loop is defined anew each time round.
    CHECK(live_names(make_loop(1)) == names{{}, {}, {1}, {1}});
}

TEST_CASE("CpsCodeTest - AConditionalTermSkipsForward") {
    static constexpr auto const &code =
        core_plan_of<from_form<chooses>, cut::suspensions>;
    static_assert(kinds_are(code, {symbol, apply, skip_if_nil, fixnum, skip,
                                   fixnum, fixnum, apply}));
    static_assert(code.steps[2].target == 5 && code.steps[4].target == 6);
    static_assert(code.steps[3].guarded && code.steps[5].guarded &&
                  !code.steps[6].guarded);
    CHECK(code.blocks[0].count == 8);
}

TEST_CASE("CpsCodeTest - ANameBoundInsideATermHasAPlaceBelowIt") {
    static constexpr auto const &code =
        core_plan_of<from_form<binds>, cut::suspensions>;
    static_assert(kinds_are(code, {symbol, apply, copy, copy, apply, copy}));
    static_assert(code.steps[1].place == 0 && code.steps[2].first == 0);
    static_assert(code.steps[4].op == builtin_op::list &&
                  code.steps[4].place == 1);
    // The value of the whole is moved down to where it belongs.
    static_assert(code.steps[5].first == 1 && code.steps[5].place == 0);
    CHECK(code.width == 3);
}
