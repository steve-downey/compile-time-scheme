// src/smd/cps/linear_program.test.cpp                                -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/linear_program.hpp>
#include <smd/cps/linear_program.hpp> // test 2nd include OK

#include <smd/cps/compile_program.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <tuple>
#include <type_traits>

namespace ex = beman::execution;

using smd::cps::chain;
using smd::cps::compile_program;
using smd::cps::continuation;
using smd::cps::linear_program;
using smd::cps::recording_receiver;
using smd::cps::run_program;
using smd::cps::x_environment;

namespace {

struct closed {
    static constexpr auto operator()() -> char const * {
        return "(+ (* 2 5) (- 10 -3))";
    }
};

struct open {
    static constexpr auto operator()() -> char const * {
        return "(+ (* x x) (- 10 3))";
    }
};

struct serious {
    static constexpr auto operator()() -> char const * {
        return "(+ (! (* x x)) (- (! (! 10)) (* x (! 3))))";
    }
};

/// Performs `!` with one of Beman's senders, so that a result can be told
/// from the inline one.
struct add_hundred {
    static auto operator()(int value) noexcept {
        return ex::just(value) |
               ex::then([](int operand) noexcept { return operand + 100; });
    }
};

/// A host whose sender may also complete with an exception.
struct may_throw {
    static auto operator()(int value) noexcept {
        return ex::just(value) | ex::then([](int operand) { return operand; });
    }
};

template <chain Chain>
using chained_by = std::integral_constant<chain, Chain>;

} // namespace

TEST_CASE("LinearProgramTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("LinearProgramTest - ProgramIsAnEmptySender") {
    static_assert(std::is_empty_v<linear_program<closed>>);
    static_assert(std::is_empty_v<linear_program<serious>>);
    static_assert(std::is_empty_v<
                  linear_program<serious, chain::tail_call, add_hundred>>);
    static_assert(ex::sender<linear_program<closed>>);
    static_assert(ex::sender<linear_program<serious>>);
    static_assert(
        std::same_as<ex::completion_signatures_of_t<linear_program<serious>,
                                                    x_environment>,
                     ex::completion_signatures<ex::set_value_t(int)>>);
    SUCCEED();
}

TEST_CASE("LinearProgramTest - FreeVariableMustBeSupplied") {
    static_assert(!ex::dependent_sender<linear_program<closed>>);
    static_assert(ex::dependent_sender<linear_program<open>>);
    static_assert(
        std::invocable<ex::sync_wait_t const &, linear_program<closed>>);
    static_assert(
        !std::invocable<ex::sync_wait_t const &, linear_program<open>>);
    SUCCEED();
}

TEST_CASE("LinearProgramTest - HostMustCompleteWithOneInt") {
    using works = linear_program<closed, chain::loop, add_hundred>;
    using fails = linear_program<closed, chain::loop, may_throw>;
    static_assert(std::invocable<ex::sync_wait_t const &, works>);
    static_assert(!std::invocable<ex::sync_wait_t const &, fails>);
    SUCCEED();
}

TEST_CASE("LinearProgramTest - ContinuationsAreReceivers") {
    using program = linear_program<serious, chain::loop, add_hundred>;
    using outer = recording_receiver<x_environment>;
    static_assert(ex::receiver<continuation<program, outer, 0>>);
    static_assert(
        ex::receiver_of<continuation<program, outer, 1>,
                        ex::completion_signatures<ex::set_value_t(int)>>);
    static_assert(std::same_as<ex::env_of_t<continuation<program, outer, 1>>,
                               x_environment>);
    SUCCEED();
}

TEST_CASE("LinearProgramTest - ClosureTypeCanBeTheTag") {
    using program = linear_program<decltype([] { return "(* (! 6) 7)"; })>;
    static_assert(run_program(program{}) == 42);
    CHECK(run_program(program{}) == 42);
}

TEMPLATE_TEST_CASE("LinearProgramTest - RunsUnderEveryChaining", "",
                   chained_by<chain::call>, chained_by<chain::tail_call>,
                   chained_by<chain::loop>) {
    using closed_program = linear_program<closed, TestType::value>;
    using open_program = linear_program<open, TestType::value>;
    using serious_program = linear_program<serious, TestType::value>;

    static_assert(run_program(closed_program{}) == 23);
    static_assert(run_program(open_program{}, x_environment{5}) == 32);
    static_assert(run_program(serious_program{}, x_environment{5}) == 20);
    static_assert(run_program(serious_program{}, x_environment{-1}) == 14);

    CHECK(run_program(closed_program{}) == 23);
    CHECK(run_program(open_program{}, x_environment{5}) == 32);
    CHECK(run_program(serious_program{}, x_environment{5}) == 20);
    CHECK(run_program(serious_program{}, x_environment{-1}) == 14);

    auto const waited = ex::sync_wait(closed_program{});
    REQUIRE(waited.has_value());
    CHECK(std::get<0>(*waited) == 23);

    auto const supplied =
        ex::sync_wait(ex::write_env(serious_program{}, x_environment{5}));
    REQUIRE(supplied.has_value());
    CHECK(std::get<0>(*supplied) == 20);
}

TEST_CASE("LinearProgramTest - ProgramsComposeWithBemanAlgorithms") {
    auto const doubled = [](int value) { return value * 2; };

    // The query reaches the program through `when_all` and `then`.
    auto const shared = ex::sync_wait(
        ex::write_env(ex::when_all(linear_program<serious>{},
                                   linear_program<open, chain::tail_call>{} |
                                       ex::then(doubled)),
                      x_environment{5}));
    REQUIRE(shared.has_value());
    CHECK(*shared == std::tuple{20, 64});
}

TEMPLATE_TEST_CASE("LinearProgramTest - HostSenderResumesTheProgram", "",
                   chained_by<chain::call>, chained_by<chain::tail_call>,
                   chained_by<chain::loop>) {
    // Each `!` connects `just | then` to the continuation at its index. There
    // is no compile-time twin, because Beman's `connect` is not constexpr.
    using program = linear_program<serious, TestType::value, add_hundred>;

    CHECK(run_program(program{}, x_environment{5}) ==
          (25 + 100) + ((10 + 100 + 100) - 5 * (3 + 100)));

    auto const waited =
        ex::sync_wait(ex::write_env(program{}, x_environment{5}));
    REQUIRE(waited.has_value());
    CHECK(std::get<0>(*waited) == -180);
}

TEST_CASE("LinearProgramTest - AgreesWithTheNestedEncoding") {
    using nested = [:compile_program(serious{}()):];
    static_assert(run_program(nested{}, x_environment{7}) ==
                  run_program(linear_program<serious>{}, x_environment{7}));
    CHECK(run_program(nested{}, x_environment{7}) ==
          run_program(linear_program<serious>{}, x_environment{7}));
}
