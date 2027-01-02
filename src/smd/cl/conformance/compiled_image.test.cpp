// src/smd/cl/conformance/compiled_image.test.cpp                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/compiled_image.hpp>
#include <smd/cl/conformance/compiled_image.hpp> // test 2nd include OK

#include <smd/cl/conformance/compiled_driver.hpp>
#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <ranges>
#include <string_view>

using smd::cl::conformance::evaluate_program;
using smd::cl::conformance::grow;
using smd::cl::conformance::program_report;
using smd::cl::conformance::run_function;
using smd::cl::conformance::run_function_in_place;
using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;

namespace {

// The compiler read, expanded, elaborated and ran this program. What is
// kept is the image, and nothing below calls the reader, the expander or
// the elaborator.
constexpr program_report image = evaluate_program(
    "(defun fib (n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2))))) "
    "(defun depth (n) (if (= n 0) 0 (+ 1 (depth (- n 1))))) "
    "(defvar *sum* 0) "
    "(defun add (n) (setq *sum* (+ *sum* n)))");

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

// FIB leaves what it allocated in the image, and the calls that follow are
// made in place into an image that holds all of it. What is checked is
// that each one goes on from the last.
TEST_CASE("CompiledImageTest - ManyCallsInPlaceIntoAnImageThatHoldsALot") {
    auto grown = grow(image);
    auto const first =
        run_function_in_place(grown, "FIB", std::array{fixnum(20)});
    REQUIRE(first.is_value());
    CHECK(first.as_value() == fixnum(6765));

    auto const all_added = std::ranges::fold_left(
        std::views::iota(1, 1001), true, [&grown](bool added, int n) {
            return added &&
                   run_function_in_place(grown, "ADD", std::array{fixnum(n)})
                       .is_value();
        });
    CHECK(all_added);
    auto const sum = run_function_in_place(grown, "ADD", std::array{fixnum(0)});
    REQUIRE(sum.is_value());
    CHECK(sum.as_value() == fixnum(500500));
}
