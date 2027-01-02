// src/smd/cps/cps_form.test.cpp -*-C++-*- SPDX-License-Identifier: Apache-2.0
// WITH LLVM-exception

#include <smd/cps/cps_form.hpp>
#include <smd/cps/cps_form.hpp> // test 2nd include OK

#include <smd/cl/eval/builtin.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

using smd::cl::eval::builtin_op;
using smd::cps::cps_binding;
using smd::cps::cps_continuation;
using smd::cps::cps_end;
using smd::cps::cps_expression;
using smd::cps::cps_expression_kind;
using smd::cps::cps_form;

namespace {

/// A form needs its symbols' names only to print a symbol, and these have
/// none.
struct no_symbols {
    [[nodiscard]] constexpr auto name(smd::cl::symbol::symbol_id) const
        -> std::string_view {
        return "?";
    }
};

constexpr auto fixnum(int n) -> cps_expression {
    return {.kind = cps_expression_kind::fixnum, .first = n};
}

constexpr auto name(int n) -> cps_expression {
    return {.kind = cps_expression_kind::name, .first = n};
}

/// A join: both arms of a conditional call `k3`.
constexpr auto make_join() -> cps_form {
    return {
        .expressions = {fixnum(1),
                        fixnum(2),
                        fixnum(3),
                        name(0),
                        name(0),
                        {.kind = cps_expression_kind::apply,
                         .op = builtin_op::null,
                         .size = 2,
                         .count = 1}},
        .bindings = {{.name = 1, .expression = 5}},
        .continuations =
            {{.end = cps_end::branch,
              .operand_end = 1,
              .operand_count = 1,
              .target = 1,
              .when_nil = 2},
             {.scope = 0, .operand_end = 2, .operand_count = 1, .target = 3},
             {.scope = 0, .operand_end = 3, .operand_count = 1, .target = 3},
             {.first_parameter = 0,
              .parameter_count = 1,
              .scope = 0,
              .binding_count = 1,
              .operand_end = 4,
              .operand_count = 1}},
        .names = 2};
}

} // namespace

TEST_CASE("CpsFormTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CpsFormTest - APartCanBeATemplateArgument") {
    static_assert(std::is_structural_v<cps_expression>);
    static_assert(std::is_structural_v<cps_binding>);
    static_assert(std::is_structural_v<cps_continuation>);
    SUCCEED();
}

TEST_CASE("CpsFormTest - OperandsAreNextToOneAnother") {
    static_assert(operand_roots(make_join(), 6, 1) == std::vector{5});
    static_assert(operand_roots(make_join(), 6, 3) == std::vector{2, 3, 5});
    CHECK(operand_roots(make_join(), 6, 3) == std::vector{2, 3, 5});
}

TEST_CASE("CpsFormTest - AConditionalCallsTwoContinuations") {
    static_assert(called_by(make_join().continuations[0]) == std::vector{1, 2});
    static_assert(called_by(make_join().continuations[1]) == std::vector{3});
    static_assert(called_by(make_join().continuations[3]).empty());
    SUCCEED();
}

TEST_CASE("CpsFormTest - PrintsAJoin") {
    constexpr std::string_view expected = "k0():\n"
                                          "  if 1 k1 k2\n"
                                          "k1() direct:\n"
                                          "  k3 2\n"
                                          "k2() direct:\n"
                                          "  k3 3\n"
                                          "k3(v0) direct:\n"
                                          "  v1 = (NULL v0)\n"
                                          "  return v0\n";
    static_assert(print_form(make_join(), no_symbols{}) == expected);
    CHECK(print_form(make_join(), no_symbols{}) == expected);
}
