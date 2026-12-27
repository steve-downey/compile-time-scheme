// src/smd/cl/conformance/driver_lambda_lists.test.cpp            -*-C++-*-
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

// Required and optional lambda lists of fifty parameters, which ANSI
// requires an implementation to accept, and lambda lists too long for the
// core. Constant evaluation keeps what each check allocates until the end
// of the file, and a program of fifty parameters needs large tables, so the
// driver's checks are split across four files, and no one of them needs as
// much memory to compile.

namespace {

constexpr auto numbered_terms(std::string_view prefix, int count)
    -> std::string {
    return std::ranges::fold_left(std::views::iota(0, count), std::string{},
                                  [prefix](std::string text, int n) {
                                      text += ' ';
                                      text += prefix;
                                      text += static_cast<char>('0' + n / 10);
                                      text += static_cast<char>('0' + n % 10);
                                      return text;
                                  });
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
        evaluate_program<smd::cl::eval::limits{}, 192, 64, 96, 64, 320, 2560>(
            source);
    return report.how.is_value() &&
           report.how.as_value() ==
               smd::cl::eval::value{value_fixnum{expected}};
}

constexpr auto fifty_required_parameters_work() -> bool {
    auto const source = "((lambda (" + numbered_terms("p", 50) +
                        ") (+ p00 p49))" + numbered_terms("", 50) + ")";
    return wide_program_yields(source, 49);
}

constexpr auto fifty_optional_parameters_work() -> bool {
    return wide_program_yields(
        "((lambda (" + initialized_terms("&optional", 50) + ") p49))", 49);
}

constexpr auto ordinary_lambda_capacity_overflows_are_diagnosed() -> bool {
    auto const too_many_parameters =
        "(lambda (" + numbered_terms("p", 65) + ") 0)";
    auto const parameters =
        evaluate_program<smd::cl::eval::limits{}, 192, 80, 96, 80, 320, 2560>(
            too_many_parameters);
    auto const too_many_arguments = "(+" + numbered_terms("", 65) + ")";
    auto const arguments =
        evaluate_program<smd::cl::eval::limits{}, 192, 80, 96, 80, 320, 2560>(
            too_many_arguments);
    return parameters.how.is_error() &&
           parameters.how.as_error().message ==
               std::string_view{"too many parameters"} &&
           arguments.how.is_error() &&
           arguments.how.as_error().message ==
               std::string_view{"too many arguments in one call"};
}
} // namespace

static_assert(fifty_required_parameters_work());
static_assert(fifty_optional_parameters_work());
static_assert(ordinary_lambda_capacity_overflows_are_diagnosed());

TEST_CASE(
    "DriverTest - RequiredAndOptionalListsMeetAnsiMinimumParameterCounts") {
    CHECK(fifty_required_parameters_work());
    CHECK(fifty_optional_parameters_work());
}
TEST_CASE("DriverTest - LambdaListCapacityOverflowsAreDiagnosed") {
    CHECK(ordinary_lambda_capacity_overflows_are_diagnosed());
}
