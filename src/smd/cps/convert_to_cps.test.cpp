// src/smd/cps/convert_to_cps.test.cpp -*-C++-*- SPDX-License-Identifier:
// Apache-2.0 WITH LLVM-exception

#include <smd/cps/convert_to_cps.hpp>
#include <smd/cps/convert_to_cps.hpp> // test 2nd include OK

#include <smd/cps/check_cps.hpp>
#include <smd/cps/core_check.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_source.hpp>
#include <smd/cps/cps_form.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

// The conversion alone, by the text of the form. There is no sender here.

using smd::cps::cut;

namespace {

/// The form of @p source, or what is wrong with it.
constexpr auto convert(std::string_view source, cut cutting = cut::signals)
    -> std::string {
    auto const program =
        smd::cps::elaborate_source<smd::cps::core_capacity{}>(source);
    if (auto const problem = check_core(program)) {
        return describe(*problem);
    }
    auto const form = convert_to_cps(program, cutting);
    if (auto const problem = check_cps(form, cutting)) {
        return describe(*problem);
    }
    return print_form(form, program.symbols);
}

/// The form of a program that is the one trivial term @p term.
auto returns(std::string const &term) -> std::string {
    return "k0():\n  return " + term + "\n";
}

struct adds {
    static constexpr auto operator()() -> char const * { return "(+ 1 2)"; }
};

} // namespace

TEST_CASE("ConvertToCpsTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("ConvertToCpsTest - ALiteralIsATrivialTerm") {
    static_assert(convert("5") == "k0():\n  return 5\n");
    CHECK(convert("5") == returns("5"));
    CHECK(convert("\"a\"") == returns("\"a\""));
    CHECK(convert("5/6") == returns("5/6"));
    CHECK(convert("100000000000000000000") == returns("100000000000000000000"));
    CHECK(convert("nil") == returns("NIL"));
}

TEST_CASE("ConvertToCpsTest - AVariableIsTheNameOfAValue") {
    // One that is bound to a constant or to another variable is the same
    // value, and needs no name.
    CHECK(convert("(let ((x 1)) x)") == returns("1"));
    CHECK(convert("(let ((x 1) (y 2)) (let ((x y) (y x)) (null x)))") ==
          returns("(NULL 2)"));
    CHECK(convert("(let ((x (null nil))) (list x x))", cut::suspensions) ==
          returns("(let (v0 (NULL NIL)) (LIST v0 v0))"));
}

TEST_CASE("ConvertToCpsTest - ByDefaultAProgramIsOneTerm") {
    CHECK(convert("(+ (if (car nil) (1+ 1) 2) 3)", cut::suspensions) ==
          returns("(+ (if (CAR NIL) (1+ 1) 2) 3)"));
}

TEST_CASE("ConvertToCpsTest - NestedCallsAreAChain") {
    static_assert(convert("(1+ (car nil))") == "k0():\n"
                                               "  perform (CAR NIL) k1\n"
                                               "k1(v0) direct:\n"
                                               "  perform (1+ v0) return\n");
    CHECK(convert("(+ 1 (car (cons 2 3)))") == "k0():\n"
                                               "  perform (CONS 2 3) k1\n"
                                               "k1(v0) direct:\n"
                                               "  perform (CAR v0) k2\n"
                                               "k2(v1) direct:\n"
                                               "  perform (+ 1 v1) return\n");
}

TEST_CASE("ConvertToCpsTest - AVariableIsReadBeforeALaterOperand") {
    // `x` is `v0` wherever it stands, so the order is right by construction.
    CHECK(convert("(let ((x (1+ 1))) (+ x (1+ x)))") ==
          "k0():\n"
          "  perform (1+ 1) k1\n"
          "k1(v0) direct:\n"
          "  perform (1+ v0) k2\n"
          "k2(v1) direct:\n"
          "  perform (+ v0 v1) return\n");
}

TEST_CASE("ConvertToCpsTest - WhatCannotMoveIsNamedBeforeASeriousOperand") {
    // A new object, and a term that signals.
    CHECK(convert("(list 1 \"a\" (car nil))") ==
          "k0():\n"
          "  v1 = \"a\"\n"
          "  perform (CAR NIL) k1\n"
          "k1(v0) direct:\n"
          "  perform (LIST 1 v1 v0) return\n");
    CHECK(convert("(+ nowhere (car nil))") ==
          "k0():\n"
          "  v1 = (signal \"unbound variable\")\n"
          "  perform (CAR NIL) k1\n"
          "k1(v0) direct:\n"
          "  perform (+ v1 v0) return\n");
}

TEST_CASE("ConvertToCpsTest - AnIfInTailPositionReturnsFromBothArms") {
    CHECK(convert("(if (car nil) (1+ 1) 2)") == "k0():\n"
                                                "  perform (CAR NIL) k1\n"
                                                "k1(v0) direct:\n"
                                                "  if v0 k2 k3\n"
                                                "k2() direct:\n"
                                                "  perform (1+ 1) return\n"
                                                "k3() direct:\n"
                                                "  return 2\n");
}

TEST_CASE("ConvertToCpsTest - AnIfWhoseValueIsUsedHasAJoin") {
    CHECK(convert("(let ((x 4)) (+ (if (evenp x) (* x 10) (car x)) 1))") ==
          "k0():\n"
          "  perform (EVENP 4) k1\n"
          "k1(v0) direct:\n"
          "  if v0 k2 k3\n"
          "k2() direct:\n"
          "  perform (* 4 10) k4\n"
          "k3() direct:\n"
          "  perform (CAR 4) k4\n"
          "k4(v1) direct:\n"
          "  perform (+ v1 1) return\n");
}

TEST_CASE("ConvertToCpsTest - AnIfWithNothingSeriousStaysATerm") {
    CHECK(convert("(1+ (if (car nil) 1 2))") == "k0():\n"
                                                "  perform (CAR NIL) k1\n"
                                                "k1(v0) direct:\n"
                                                "  perform (1+ (if v0 1 2)) "
                                                "return\n");
}

TEST_CASE("ConvertToCpsTest - ANestedIfSharesTheJoin") {
    CHECK(convert("(+ (if (car nil) (if (null nil) (1+ 1) 2) (1+ 3)) 5)") ==
          "k0():\n"
          "  perform (CAR NIL) k1\n"
          "k1(v0) direct:\n"
          "  if v0 k2 k3\n"
          "k2() direct:\n"
          "  if (NULL NIL) k5 k6\n"
          "k3() direct:\n"
          "  perform (1+ 3) k4\n"
          "k4(v1) direct:\n"
          "  perform (+ v1 5) return\n"
          "k5() direct:\n"
          "  perform (1+ 1) k4\n"
          "k6() direct:\n"
          "  k4 2\n");
}

TEST_CASE("ConvertToCpsTest - AnIfAsATestHasAJoinToo") {
    CHECK(convert("(if (if (car nil) (1+ 1) nil) 2 (1+ 3))") ==
          "k0():\n"
          "  perform (CAR NIL) k1\n"
          "k1(v0) direct:\n"
          "  if v0 k2 k3\n"
          "k2() direct:\n"
          "  perform (1+ 1) k4\n"
          "k3() direct:\n"
          "  k4 NIL\n"
          "k4(v1) direct:\n"
          "  if v1 k5 k6\n"
          "k5() direct:\n"
          "  return 2\n"
          "k6() direct:\n"
          "  perform (1+ 3) return\n");
}

TEST_CASE("ConvertToCpsTest - ALambdaAppliedInPlaceBindsItsParameters") {
    CHECK(convert("((lambda (x y) (- x y)) (car nil) 2)") ==
          "k0():\n"
          "  perform (CAR NIL) k1\n"
          "k1(v0) direct:\n"
          "  perform (- v0 2) return\n");
}

TEST_CASE("ConvertToCpsTest - AFormEvaluatedForEffectIsKept") {
    CHECK(convert("(progn 1 (car 1) 2)") == "k0():\n"
                                            "  perform (CAR 1) k1\n"
                                            "k1(v0) direct:\n"
                                            "  return 2\n");
    CHECK(convert("(progn 1 (car 1) 2)", cut::suspensions) ==
          returns("(let (v0 (CAR 1)) 2)"));
}

TEST_CASE("ConvertToCpsTest - TheFormOfATagIsAConstant") {
    static_assert(
        smd::cps::cps_form_of<adds, cut::suspensions>.continuations.size() ==
        1);
    static_assert(
        smd::cps::cps_form_of<adds, cut::signals>.continuations[0].end ==
        smd::cps::cps_end::perform);
    SUCCEED();
}
