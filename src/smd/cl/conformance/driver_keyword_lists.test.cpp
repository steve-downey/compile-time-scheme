// src/smd/cl/conformance/driver_keyword_lists.test.cpp           -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/conformance/driver.hpp> // test 2nd include OK

#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/environment.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/machine.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <variant>

using smd::cl::conformance::evaluate_program;
using smd::cl::eval::value_fixnum;
using smd::cl::eval::value_symbol;

// Keyword and auxiliary lambda lists of fifty parameters, which ANSI
// requires an implementation to accept, and the limits their bindings obey.
// Constant evaluation keeps what each check allocates until the end of the
// file, and a program of fifty parameters needs large tables, so the
// driver's checks are split across four files, and no one of them needs as
// much memory to compile.

namespace {

template <smd::cl::eval::limits Limits>
constexpr auto error_is(std::string_view source, std::string_view message)
    -> bool {
    auto const report = evaluate_program<Limits>(source);
    return report.how.is_error() && report.how.as_error().message == message;
}

constexpr auto initialized_terms(std::string_view marker, int count)
    -> std::string {
    return std::ranges::fold_left(std::views::iota(0, count),
                                  std::string{marker},
                                  [](std::string text, int n) {
                                      text += " (p";
                                      text += static_cast<char>('0' + n / 10);
                                      text += static_cast<char>('0' + n % 10);
                                      text += ' ';
                                      text += static_cast<char>('0' + n / 10);
                                      text += static_cast<char>('0' + n % 10);
                                      text += ')';
                                      return text;
                                  });
}

constexpr auto wide_program_yields(std::string_view source, int expected)
    -> bool {
    auto const report =
        evaluate_program<smd::cl::eval::limits{}, 192, 64, 96, 64, 384, 3072>(
            source);
    return report.how.is_value() &&
           report.how.as_value() ==
               smd::cl::eval::value{value_fixnum{expected}};
}

constexpr auto fifty_keyword_parameters_work() -> bool {
    return wide_program_yields(
        "((lambda (" + initialized_terms("&key", 50) + ") p49))", 49);
}

constexpr auto fifty_aux_parameters_work() -> bool {
    return wide_program_yields(
        "((lambda (" + initialized_terms("&aux", 50) + ") p49))", 49);
}

constexpr auto keyword_aux_binding_obeys_limits() -> bool {
    using smd::cl::eval::limits;
    return error_is<limits{.cells = 0}>("((lambda (&key x) x))",
                                        "heap is full") &&
           error_is<limits{.cells = 0}>("((lambda (&aux x) x))",
                                        "heap is full") &&
           error_is<limits{.frames = 8}>("(defun f (&key (x (f))) x) (f)",
                                         "control stack overflow") &&
           error_is<limits{.steps = 80}>("(defun f (&aux (x (f))) x) (f)",
                                         "evaluation step limit exceeded");
}
} // namespace

static_assert(fifty_keyword_parameters_work());
static_assert(fifty_aux_parameters_work());
static_assert(keyword_aux_binding_obeys_limits());

TEST_CASE("DriverTest - KeywordAndAuxListsMeetAnsiMinimumParameterCounts") {
    CHECK(fifty_keyword_parameters_work());
    CHECK(fifty_aux_parameters_work());
}
TEST_CASE("DriverTest - KeywordAndAuxBindingObeysLimits") {
    CHECK(keyword_aux_binding_obeys_limits());
}
