// src/smd/cl/conformance/image.test.cpp                           -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/image.hpp>
#include <smd/cl/conformance/image.hpp> // test 2nd include OK

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>

using smd::cl::conformance::call_function;
using smd::cl::conformance::evaluate_program;
using smd::cl::conformance::program_report;
using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;

namespace {

constexpr auto fixnum(int n) -> value { return value{value_fixnum{n}}; }

// Calls @p name in @p image on the fixnums @p args and says whether the
// call completed with the fixnum @p expected.
template <std::size_t N>
constexpr auto calling_yields(program_report const &image,
                              std::string_view name,
                              std::array<int, N> const &args, int expected)
    -> bool {
    std::array<value, N> values{};
    std::ranges::transform(args, values.begin(), fixnum);
    auto const done =
        call_function(image, name, std::span<value const>{values}).how;
    return done.is_value() && done.as_value() == fixnum(expected);
}

// Two programs that only define things. Each is an image: it is built
// here, by the compiler, and called below by the compiler and again by the
// machine in the test executable.
constexpr program_report arithmetic =
    evaluate_program("(defun fact (n) (if (< n 2) 1 (* n (fact (- n 1))))) "
                     "(defun add3 (a b c) (+ a b c))");

constexpr program_report counter =
    evaluate_program("(defvar *count* 0) "
                     "(defun bump (by) (setq *count* (+ *count* by)))");

constexpr auto a_defined_function_is_called() -> bool {
    return calling_yields(arithmetic, "FACT", std::array{10}, 3628800) &&
           calling_yields(arithmetic, "ADD3", std::array{1, 2, 3}, 6);
}

// A builtin is a function in the image like any other.
constexpr auto a_builtin_is_called() -> bool {
    return calling_yields(arithmetic, "+", std::array{2, 3}, 5);
}

// The call runs in a copy. What it changes is in the image it returns and
// not in the image it was given.
constexpr auto a_call_leaves_its_image_as_it_was() -> bool {
    std::array const one{fixnum(1)};
    auto const once = call_function(counter, "BUMP", one);
    auto const twice = call_function(once, "BUMP", one);
    auto const again = call_function(counter, "BUMP", one);
    return once.how.is_value() && once.how.as_value() == fixnum(1) &&
           twice.how.is_value() && twice.how.as_value() == fixnum(2) &&
           again.how.is_value() && again.how.as_value() == fixnum(1);
}

constexpr auto a_missing_function_is_an_error() -> bool {
    std::array<value, 0> const none{};
    auto const unknown = call_function(arithmetic, "NO-SUCH-FUNCTION", none);
    // COUNTER has *COUNT* as a variable and not as a function.
    auto const variable = call_function(counter, "*COUNT*", none);
    return unknown.how.is_error() && variable.how.is_error();
}

constexpr auto a_call_with_too_few_arguments_is_an_error() -> bool {
    std::array<value, 0> const none{};
    return call_function(arithmetic, "FACT", none).how.is_error();
}

// A closure kept in the image captured a block that has exited. Calling it
// later is the error it would have been in the run that made it, and not
// an exit from a block the later call is in. AGAIN is inside four blocks
// when it calls the closure, so a machine that numbered its activations
// from the wrong place would give one of them the number the closure
// holds.
constexpr std::string_view stale_exit =
    "(defun make () (block b (lambda () (return-from b 1)))) "
    "(defvar *k* (make)) "
    "(defun remake () (setq *k* (make)) 0) "
    "(defun again () "
    "  (block b (block b (block b (block b (funcall *k*) 2)))))";

constexpr auto target_had_exited(program_report const &called) -> bool {
    return called.how.is_error() &&
           std::string_view{called.how.as_error().message}.contains(
               "already exited");
}

constexpr auto an_exited_block_stays_exited() -> bool {
    std::array<value, 0> const none{};
    auto const image = evaluate_program(stale_exit);
    // The closure was made while the image was built.
    auto const later = call_function(image, "AGAIN", none);
    // The closure was made by an earlier call, and the image that call
    // returned carries the count the next call goes on from.
    auto const remade = call_function(image, "REMAKE", none);
    auto const after = call_function(remade, "AGAIN", none);
    return target_had_exited(later) && remade.how.is_value() &&
           target_had_exited(after);
}

constexpr auto a_failed_image_is_not_called() -> bool {
    std::array<value, 0> const none{};
    auto const failed = evaluate_program("(defun f () 1) (car 2)");
    return failed.how.is_error() &&
           call_function(failed, "F", none).how.is_error();
}

} // namespace

static_assert(a_defined_function_is_called());
static_assert(a_builtin_is_called());
static_assert(a_call_leaves_its_image_as_it_was());
static_assert(a_missing_function_is_an_error());
static_assert(a_call_with_too_few_arguments_is_an_error());
static_assert(an_exited_block_stays_exited());
static_assert(a_failed_image_is_not_called());

TEST_CASE("ImageTest - HeaderIsIdempotent") { REQUIRE(true); }

// The images above were built by the compiler. Here the machine that runs
// them is ordinary code in this executable.
TEST_CASE("ImageTest - AnImageBuiltByTheCompilerRunsAtRunTime") {
    CHECK(a_defined_function_is_called());
    CHECK(a_builtin_is_called());
    CHECK(a_call_leaves_its_image_as_it_was());
}

TEST_CASE("ImageTest - CallsThatCannotBeMade") {
    CHECK(a_missing_function_is_an_error());
    CHECK(a_call_with_too_few_arguments_is_an_error());
}

TEST_CASE("ImageTest - AnExitedBlockStaysExited") {
    CHECK(an_exited_block_stays_exited());
}
