// src/smd/cps/evaluate_cps.test.cpp -*-C++-*- SPDX-License-Identifier:
// Apache-2.0 WITH LLVM-exception

#include <smd/cps/evaluate_cps.hpp>
#include <smd/cps/evaluate_cps.hpp> // test 2nd include OK

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cps/convert_to_cps.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_runtime.hpp>
#include <smd/cps/core_source.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string_view>

// The conversion and the interpreter of its result, with no sender. The
// corpus is in cps_corpus.test.cpp.

using smd::cl::eval::outcome;
using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;
using smd::cps::cps_end;
using smd::cps::cps_expression_kind;
using smd::cps::cps_form;
using smd::cps::cut;

namespace {

constexpr auto fixnum(int n) -> outcome {
    return outcome{value{value_fixnum{n}}};
}

/// Whether both forms of @p source give what the machine gives.
constexpr auto agrees(std::string_view source) -> bool {
    auto const program =
        smd::cps::elaborate_source<smd::cps::core_capacity{}>(source);
    auto const expected = smd::cl::conformance::evaluate_program(source).how;
    auto const agrees_with = [&](cut cutting) {
        smd::cps::default_heap heap;
        auto const form = convert_to_cps(program, cutting);
        return smd::cps::same_outcome(evaluate_cps(form, heap), expected);
    };
    return agrees_with(cut::suspensions) && agrees_with(cut::signals);
}

/// A continuation that calls itself for ever.
constexpr auto make_endless() -> cps_form {
    return {.expressions = {{.kind = cps_expression_kind::fixnum}},
            .continuations = {{.end = cps_end::branch,
                               .operand_end = 1,
                               .operand_count = 1,
                               .target = 1,
                               .when_nil = 1},
                              {.scope = 0,
                               .end = cps_end::branch,
                               .operand_end = 1,
                               .operand_count = 1,
                               .target = 1,
                               .when_nil = 1}}};
}

} // namespace

TEST_CASE("EvaluateCpsTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("EvaluateCpsTest - AgreesWithTheMachineInAConstantExpression") {
    static_assert(agrees("(let ((x 4)) (+ (if (evenp x) (* x 10) (car x))"
                         "                (if (> x 9) 1 (if nil 2 3))))"));
    static_assert(agrees("(let ((c (cons 1 2)))"
                         "  (+ (car c) (car (rplaca c 10))))"));
    static_assert(agrees("(+ (car 1) (no-such-function))"));
    CHECK(agrees("(+ (car 1) (no-such-function))"));
}

TEST_CASE("EvaluateCpsTest - GivesWhatTheSourceSays") {
    constexpr auto run = [](std::string_view source) {
        auto const program =
            smd::cps::elaborate_source<smd::cps::core_capacity{}>(source);
        smd::cps::default_heap heap;
        return evaluate_cps(convert_to_cps(program, cut::signals), heap);
    };
    CHECK(run("(let ((c (cons 1 2))) (+ (car c) (car (rplaca c 10))))") ==
          fixnum(11));
    CHECK(run("(if (if (car nil) (1+ 1) nil) 2 (1+ 3))") == fixnum(4));
}

TEST_CASE("EvaluateCpsTest - StopsAfterItsBudget") {
    smd::cps::default_heap heap;
    CHECK(evaluate_cps(make_endless(), heap, 100).is_error());
}
