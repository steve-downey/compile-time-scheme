// src/smd/cps/instructions.test.cpp                                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/instructions.hpp>
#include <smd/cps/instructions.hpp> // test 2nd include OK

#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <tuple>
#include <type_traits>

namespace ex = beman::execution;

using smd::cps::binary;
using smd::cps::get_x;
using smd::cps::literal;
using smd::cps::operation;
using smd::cps::run_program;
using smd::cps::supplies_x;
using smd::cps::variable;
using smd::cps::x_environment;

namespace {

using six_minus_two = binary<operation::subtract, literal<6>, literal<2>>;
using x_minus_one = binary<operation::subtract, variable, literal<1>>;

template <class Sender, class Env>
concept completes_with_int =
    std::same_as<ex::completion_signatures_of_t<Sender, Env>,
                 ex::completion_signatures<ex::set_value_t(int)>>;

} // namespace

TEST_CASE("InstructionsTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("InstructionsTest - ModelTheSenderConcepts") {
    // `sender_in` is not asserted: in the vendored Beman it holds for every
    // sender, whether or not the environment is adequate. Naming the
    // signatures is what checks them.
    static_assert(ex::sender<literal<1>>);
    static_assert(ex::sender<x_minus_one>);
    static_assert(completes_with_int<literal<1>, ex::env<>>);
    static_assert(completes_with_int<six_minus_two, ex::env<>>);
    static_assert(completes_with_int<x_minus_one, x_environment>);
    static_assert(std::is_empty_v<x_minus_one>);
    SUCCEED();
}

TEST_CASE("InstructionsTest - FreeVariableMustBeSupplied") {
    static_assert(!ex::dependent_sender<six_minus_two>);
    static_assert(ex::dependent_sender<variable>);
    static_assert(ex::dependent_sender<x_minus_one>);

    using supplied = decltype(ex::write_env(x_minus_one{}, x_environment{5}));
    static_assert(std::invocable<ex::sync_wait_t const &, six_minus_two>);
    static_assert(std::invocable<ex::sync_wait_t const &, supplied>);
    static_assert(!std::invocable<ex::sync_wait_t const &, x_minus_one>);
    SUCCEED();
}

TEST_CASE("InstructionsTest - EnvironmentQueryIsForwarding") {
    static_assert(ex::forwarding_query(get_x));
    static_assert(supplies_x<x_environment>);
    static_assert(!supplies_x<ex::env<>>);
    static_assert(get_x(x_environment{7}) == 7);
    CHECK(get_x(x_environment{7}) == 7);
}

TEST_CASE("InstructionsTest - RunWithoutBemanAlgorithms") {
    static_assert(run_program(literal<9>{}) == 9);
    static_assert(run_program(six_minus_two{}) == 4);
    static_assert(run_program(variable{}, x_environment{5}) == 5);
    static_assert(run_program(x_minus_one{}, x_environment{5}) == 4);

    CHECK(run_program(literal<9>{}) == 9);
    CHECK(run_program(six_minus_two{}) == 4);
    CHECK(run_program(variable{}, x_environment{5}) == 5);
    CHECK(run_program(x_minus_one{}, x_environment{5}) == 4);
}

TEST_CASE("InstructionsTest - RunUnderSyncWait") {
    auto const closed = ex::sync_wait(six_minus_two{});
    REQUIRE(closed.has_value());
    CHECK(std::get<0>(*closed) == 4);

    auto const open =
        ex::sync_wait(ex::write_env(x_minus_one{}, x_environment{5}));
    REQUIRE(open.has_value());
    CHECK(std::get<0>(*open) == 4);
}
