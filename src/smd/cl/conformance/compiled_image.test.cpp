// src/smd/cl/conformance/compiled_image.test.cpp                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/compiled_image.hpp>
#include <smd/cl/conformance/compiled_image.hpp> // test 2nd include OK

#include <smd/cl/conformance/compiled_driver.hpp>
#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string_view>

using smd::cl::conformance::evaluate_program;
using smd::cl::conformance::grow;
using smd::cl::conformance::program_report;
using smd::cl::conformance::run_function;
using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;

namespace {

// The compiler read, expanded, elaborated and ran this program. What is
// kept is the image, and nothing below calls the reader, the expander or
// the elaborator.
constexpr program_report image = evaluate_program(
    "(defun fib (n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2))))) "
    "(defun depth (n) (if (= n 0) 0 (+ 1 (depth (- n 1)))))");

constexpr auto fixnum(int n) -> value { return value{value_fixnum{n}}; }

} // namespace

TEST_CASE("CompiledImageTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CompiledImageTest - ACallTooBigForTheImageRunsInAGrownOne") {
    std::array<value, 1> const twenty{fixnum(20)};

    // The image has what the program left of 1024 cells.
    auto const fixed = run_function(image, "FIB", twenty);
    REQUIRE(fixed.how.is_error());
    CHECK(std::string_view{fixed.how.as_error().message} == "heap is full");

    auto const grown = run_function(grow(image), "FIB", twenty);
    REQUIRE(grown.how.is_value());
    CHECK(grown.how.as_value() == fixnum(6765));
}

TEST_CASE("CompiledImageTest - ACallRecursesPastTheImagesStack") {
    std::array<value, 1> const deep{fixnum(20000)};

    // The image has 256 frames.
    auto const fixed = run_function(image, "DEPTH", deep);
    REQUIRE(fixed.how.is_error());
    CHECK(std::string_view{fixed.how.as_error().message} ==
          "control stack overflow");

    auto const grown = run_function(grow(image), "DEPTH", deep);
    REQUIRE(grown.how.is_value());
    CHECK(grown.how.as_value() == fixnum(20000));
}

TEST_CASE("CompiledImageTest - AGrownImageIsCalledAgain") {
    auto const first = run_function(grow(image), "FIB", std::array{fixnum(15)});
    REQUIRE(first.how.is_value());
    CHECK(first.how.as_value() == fixnum(610));

    // A call returns a grown image, which is called in turn.
    auto const second = run_function(first, "FIB", std::array{fixnum(16)});
    REQUIRE(second.how.is_value());
    CHECK(second.how.as_value() == fixnum(987));
}
