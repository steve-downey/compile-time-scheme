// src/smd/cl/conformance/compiled_driver.test.cpp                 -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/compiled_driver.hpp>
#include <smd/cl/conformance/compiled_driver.hpp> // test 2nd include OK

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string_view>

using smd::cl::conformance::evaluate_or_run_program;
using smd::cl::conformance::evaluate_program;
using smd::cl::conformance::program_report;
using smd::cl::conformance::run_function;
using smd::cl::conformance::run_function_in_place;
using smd::cl::conformance::run_program;
using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;

namespace {

constexpr std::string_view three_forms =
    "(defun a () 1) (defun b () (+ (a) 1)) (b)";

constexpr auto yields(std::string_view source, int expected) -> bool {
    auto const done = evaluate_or_run_program(source).how;
    return done.is_value() && done.as_value() == value{value_fixnum{expected}};
}

// Each of these is asked twice below: by the compiler, which evaluates the
// program itself, and at run time, where the program runs in the copy of
// the driver that compiled_driver.cpp holds.
constexpr auto a_program_yields_its_value() -> bool {
    auto const one_form = yields("(+ 1 2)", 3);
    auto const several = yields(three_forms, 2);
    return one_form && several;
}

constexpr auto a_failure_is_reported() -> bool {
    auto const nothing_to_read = evaluate_or_run_program("").how.is_error();
    auto const fails_when_run =
        evaluate_or_run_program("(car 2)").how.is_error();
    return nothing_to_read && fails_when_run;
}

constexpr auto the_witness_is_reported() -> bool {
    auto const defined = evaluate_or_run_program("(defun ran () 1)", "RAN");
    auto const absent = evaluate_or_run_program("1", "RAN");
    return defined.witness_defined && !absent.witness_defined;
}

// What the compiler made of a program, kept to compare with what the
// compiled driver makes of the same source.
constexpr value forty_two = evaluate_program("(* 6 7)").how.as_value();
constexpr value two = evaluate_program(three_forms).how.as_value();

// A program the compiler read, expanded, elaborated and ran, kept whole.
// Nothing of it is compiled again in the executable but the image itself.
constexpr std::string_view fibonacci_source =
    "(defun fib (n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))";
constexpr program_report fibonacci = evaluate_program(fibonacci_source);

} // namespace

static_assert(a_program_yields_its_value());
static_assert(a_failure_is_reported());
static_assert(the_witness_is_reported());
static_assert(forty_two == value{value_fixnum{42}});

TEST_CASE("CompiledDriverTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CompiledDriverTest - PredicatesHoldAtRunTime") {
    CHECK(a_program_yields_its_value());
    CHECK(a_failure_is_reported());
    CHECK(the_witness_is_reported());
}

TEST_CASE("CompiledDriverTest - RunTimeAgreesWithTheCompiler") {
    auto const product = run_program("(* 6 7)");
    REQUIRE(product.how.is_value());
    CHECK(product.how.as_value() == forty_two);

    auto const sum = run_program(three_forms);
    REQUIRE(sum.how.is_value());
    CHECK(sum.how.as_value() == two);
}

// The function was elaborated by the compiler, and the machine that runs
// it is the copy compiled_driver.cpp holds.
TEST_CASE("CompiledDriverTest - AnImageBuiltByTheCompilerRunsHere") {
    REQUIRE(fibonacci.how.is_value());
    std::array const seven{value{value_fixnum{7}}};
    auto const called = run_function(fibonacci, "FIB", seven);
    REQUIRE(called.how.is_value());
    CHECK(called.how.as_value() == value{value_fixnum{13}});

    std::array<value, 0> const none{};
    CHECK(run_function(fibonacci, "NO-SUCH-FUNCTION", none).how.is_error());
}

// A call in the image itself. The image is built here, at run time, and
// it can still be called after a call that could not be made and after a
// call that failed in the machine.
TEST_CASE("CompiledDriverTest - AnImageIsCalledInPlace") {
    auto image = run_program(fibonacci_source);
    REQUIRE(image.how.is_value());
    std::array const seven{value{value_fixnum{7}}};
    auto const called = run_function_in_place(image, "FIB", seven);
    REQUIRE(called.is_value());
    CHECK(called.as_value() == value{value_fixnum{13}});

    std::array<value, 0> const none{};
    CHECK(run_function_in_place(image, "NO-SUCH-FUNCTION", none).is_error());
    // FIB wants an argument, and the machine is what finds that out.
    CHECK(run_function_in_place(image, "FIB", none).is_error());
    auto const again = run_function_in_place(image, "FIB", seven);
    REQUIRE(again.is_value());
    CHECK(again.as_value() == value{value_fixnum{13}});
}

TEST_CASE("CompiledDriverTest - ProgramsDoNotShareATable") {
    auto const replaced = run_program("(defun car (x) 42) (car 7)");
    auto const untouched = run_program("(car (cons 1 2))");
    REQUIRE(replaced.how.is_value());
    REQUIRE(untouched.how.is_value());
    CHECK(replaced.how.as_value() == value{value_fixnum{42}});
    CHECK(untouched.how.as_value() == value{value_fixnum{1}});
}
