// src/smd/cps/check_cps.test.cpp -*-C++-*- SPDX-License-Identifier: Apache-2.0
// WITH LLVM-exception

#include <smd/cps/check_cps.hpp>
#include <smd/cps/check_cps.hpp> // test 2nd include OK

#include <smd/cl/eval/builtin.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/cps_form.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

using smd::cl::eval::builtin_op;
using smd::cps::cps_entry;
using smd::cps::cps_expression;
using smd::cps::cps_expression_kind;
using smd::cps::cps_form;
using smd::cps::cps_problem;
using smd::cps::cps_rule;
using smd::cps::cut;
using enum smd::cps::cps_end;

// Nothing the conversion makes breaks a rule, so every form here is built by
// hand: a good one, and then one change to it for each way to be wrong.

namespace {

constexpr auto fixnum(int n) -> cps_expression {
    return {.kind = cps_expression_kind::fixnum, .first = n};
}

constexpr auto name(int n) -> cps_expression {
    return {.kind = cps_expression_kind::name, .first = n};
}

constexpr auto car_of_one() -> cps_expression {
    return {.kind = cps_expression_kind::apply,
            .op = builtin_op::car,
            .size = 2,
            .count = 1};
}

/// @code
/// k0():
///   v0 = 7
///   perform (CAR v0) k1
/// k1(v1) direct:
///   if v1 k2 k3
/// k2() direct:
///   k4 1
/// k3() direct:
///   k4 2
/// k4(v2) direct:
///   return v0
/// @endcode
/// `k2` to `k4` are in the scope of `k1`.
constexpr auto make_good() -> cps_form {
    return {
        .expressions = {fixnum(7), name(0), name(1), fixnum(1), fixnum(2),
                        name(0)},
        .bindings = {{.name = 0, .expression = 0}},
        .continuations =
            {{.binding_count = 1,
              .end = perform,
              .op = builtin_op::car,
              .operand_end = 2,
              .operand_count = 1,
              .target = 1},
             {.first_parameter = 1,
              .parameter_count = 1,
              .scope = 0,
              .end = branch,
              .operand_end = 3,
              .operand_count = 1,
              .target = 2,
              .when_nil = 3},
             {.scope = 1, .operand_end = 4, .operand_count = 1, .target = 4},
             {.scope = 1, .operand_end = 5, .operand_count = 1, .target = 4},
             {.first_parameter = 2,
              .parameter_count = 1,
              .scope = 1,
              .operand_end = 6,
              .operand_count = 1}},
        .names = 3};
}

/// What is wrong with the good form after @p change.
constexpr auto check_changed(auto change, cut cutting = cut::signals)
    -> std::optional<cps_problem> {
    auto form = make_good();
    change(form);
    return check_cps(form, cutting);
}

/// The good form in two function bodies: `k4` belongs to another one than the
/// continuations that call it, as if a function returned to it.
constexpr auto make_two_bodies() -> cps_form {
    auto form = make_good();
    form.continuations[4].body = 1;
    return form;
}

} // namespace

TEST_CASE("CheckCpsTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CheckCpsTest - AcceptsAGoodForm") {
    static_assert(!check_cps(make_good(), cut::signals));
    CHECK_FALSE(check_cps(make_good(), cut::signals));
}

TEST_CASE("CheckCpsTest - ShapeIsARule") {
    constexpr auto breaks_shape = [](auto change) {
        auto const problem = check_changed(change);
        return problem && problem->rule == cps_rule::shape;
    };
    // No continuation at all.
    static_assert(breaks_shape([](cps_form &f) { f.continuations.clear(); }));
    // A label, a name and a binding that do not exist.
    CHECK(breaks_shape([](cps_form &f) { f.continuations[2].target = 9; }));
    CHECK(breaks_shape([](cps_form &f) { f.expressions[1].first = 9; }));
    CHECK(breaks_shape(
        [](cps_form &f) { f.continuations[0].binding_count = 2; }));
    CHECK(breaks_shape([](cps_form &f) { f.bindings[0].expression = 99; }));
    // A scope has to come first, and only one continuation is in none.
    CHECK(breaks_shape([](cps_form &f) { f.continuations[2].scope = 3; }));
    CHECK(breaks_shape([](cps_form &f) { f.continuations[2].scope = -1; }));
    // Operands that are not there, or not as many as the node needs.
    CHECK(breaks_shape(
        [](cps_form &f) { f.continuations[0].operand_count = 3; }));
    CHECK(breaks_shape([](cps_form &f) {
        f.expressions[1].kind = cps_expression_kind::choose;
    }));
    CHECK(breaks_shape([](cps_form &f) { f.expressions[0].size = 2; }));
    CHECK(breaks_shape([](cps_form &f) { f.expressions[0].size = 0; }));
    // A conditional has one test.
    CHECK(breaks_shape(
        [](cps_form &f) { f.continuations[1].operand_count = 2; }));
    // Text that is not there.
    CHECK(breaks_shape([](cps_form &f) {
        f.expressions[0] = {.kind = cps_expression_kind::string, .second = 1};
    }));
}

TEST_CASE("CheckCpsTest - ANameIsDefinedOnce") {
    // The parameter of a join, by a name that is bound already.
    static_assert(check_changed([](cps_form &f) {
                      f.continuations[4].first_parameter = 1;
                  }) == cps_problem{cps_rule::defined_once, 4, 1});
    // Not even where the other definition is out of sight.
    CHECK(check_changed([](cps_form &f) {
              f.continuations[2].first_binding = 1;
              f.continuations[2].binding_count = 1;
              f.bindings.push_back({.name = 2, .expression = 3});
          }) == cps_problem{cps_rule::defined_once, 4, 2});
}

TEST_CASE("CheckCpsTest - ANameIsUsedInItsScope") {
    // `k0` uses what `k1` is given.
    static_assert(check_changed([](cps_form &f) {
                      f.expressions[1].first = 1;
                  }) == cps_problem{cps_rule::name_in_scope, 0, 1});
    // The join uses what is bound in only one of the arms.
    CHECK(check_changed([](cps_form &f) {
              f.names = 4;
              f.continuations[2].first_binding = 1;
              f.continuations[2].binding_count = 1;
              f.bindings.push_back({.name = 3, .expression = 3});
              f.expressions[5].first = 3;
          }) == cps_problem{cps_rule::name_in_scope, 4, 3});
    // A binding uses itself.
    CHECK(check_changed([](cps_form &f) { f.expressions[0] = name(0); }) ==
          cps_problem{cps_rule::name_in_scope, 0, 0});
}

TEST_CASE("CheckCpsTest - ANameBoundInsideATermIsVisibleOnlyThere") {
    // (let (v3 1) v3) is good, and a use of `v3` after it is not.
    constexpr auto binds_inside = [](cps_form &f) {
        f.names = 4;
        f.expressions = {fixnum(7),
                         name(0),
                         name(1),
                         fixnum(1),
                         fixnum(2),
                         fixnum(1),
                         name(3),
                         {.kind = cps_expression_kind::bind,
                          .size = 3,
                          .count = 2,
                          .first = 3}};
        f.continuations[4].operand_end = 8;
    };
    static_assert(!check_changed(binds_inside));
    CHECK_FALSE(check_changed(binds_inside));
    CHECK(check_changed([=](cps_form &f) {
              binds_inside(f);
              // The value of `v3` uses `v3`.
              f.expressions[5] = name(3);
          }) == cps_problem{cps_rule::name_in_scope, 4, 3});
    CHECK(check_changed([=](cps_form &f) {
              binds_inside(f);
              f.expressions.push_back(name(3));
              f.continuations[4].operand_end = 9;
          }) == cps_problem{cps_rule::name_in_scope, 4, 3});
}

TEST_CASE("CheckCpsTest - AContinuationIsCalledInItsScope") {
    // `k0` is outside the scope of `k2`.
    static_assert(check_changed([](cps_form &f) {
                      f.continuations[0].target = 4;
                  }) == cps_problem{cps_rule::label_in_scope, 0, 4});
    // `k4` is hidden inside one arm, and the other one calls it.
    CHECK(check_changed([](cps_form &f) { f.continuations[4].scope = 2; }) ==
          cps_problem{cps_rule::label_in_scope, 3, 4});
    // Nothing calls the first continuation.
    CHECK(check_changed([](cps_form &f) { f.continuations[2].target = 0; }) ==
          cps_problem{cps_rule::label_in_scope, 2, 0});
}

TEST_CASE("CheckCpsTest - ACallGivesEachParameterAValue") {
    static_assert(check_changed([](cps_form &f) {
                      f.continuations[2].operand_count = 0;
                  }) == cps_problem{cps_rule::argument_count, 2, 4});
    // The arms of a conditional are given nothing.
    CHECK(check_changed([](cps_form &f) { f.continuations[1].when_nil = 4; }) ==
          cps_problem{cps_rule::argument_count, 1, 4});
    // A serious term gives one value.
    CHECK(check_changed([](cps_form &f) {
              f.continuations[1].parameter_count = 0;
              f.expressions[2] = fixnum(0);
          }) == cps_problem{cps_rule::argument_count, 0, 1});
    // So does a return.
    CHECK(check_changed([](cps_form &f) {
              f.continuations[4].operand_count = 0;
          }) == cps_problem{cps_rule::argument_count, 4, smd::cps::cps_return});
}

TEST_CASE("CheckCpsTest - AnOperandContainsNoSeriousTerm") {
    constexpr auto nests = [](cps_form &f) {
        f.expressions.push_back(fixnum(1));
        f.expressions.push_back(car_of_one());
        f.continuations[4].operand_end = 8;
    };
    static_assert(check_changed(nests) ==
                  cps_problem{cps_rule::trivial_operand, 4, 7});
    CHECK(check_changed(nests) == cps_problem{cps_rule::trivial_operand, 4, 7});
    // The same term is not serious by default.
    CHECK_FALSE(check_changed(nests, cut::suspensions));
}

TEST_CASE("CheckCpsTest - AContinuationCalledFromAnotherBodyIsErased") {
    static_assert(check_cps(make_two_bodies(), cut::signals) ==
                  cps_problem{cps_rule::entry_mark, 4, 4});
    CHECK(check_cps(make_two_bodies(), cut::signals) ==
          cps_problem{cps_rule::entry_mark, 4, 4});

    auto marked = make_two_bodies();
    mark_entries(marked);
    CHECK_FALSE(check_cps(marked, cut::signals));
    CHECK(marked.continuations[4].entry == cps_entry::erased);
    CHECK(marked.continuations[1].entry == cps_entry::direct);
}

TEST_CASE("CheckCpsTest - AnErasedMarkIsAlwaysAllowed") {
    CHECK_FALSE(check_changed(
        [](cps_form &f) { f.continuations[1].entry = cps_entry::erased; }));
}

TEST_CASE("CheckCpsTest - DescribesEveryRule") {
    for (auto const rule :
         {cps_rule::shape, cps_rule::defined_once, cps_rule::name_in_scope,
          cps_rule::label_in_scope, cps_rule::argument_count,
          cps_rule::trivial_operand, cps_rule::entry_mark}) {
        CHECK_FALSE(describe(cps_problem{rule, 1, 2}).empty());
    }
    CHECK(describe(cps_problem{cps_rule::name_in_scope, 4, 3}) ==
          "in k4: v3 is not in scope");
}
