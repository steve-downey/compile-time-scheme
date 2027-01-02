// src/smd/cps/erased_sender.test.cpp                                 -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/erased_sender.hpp>
#include <smd/cps/erased_sender.hpp> // test 2nd include OK

#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/frame_arena.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/linear_program.hpp>
#include <smd/cps/recursive_functions.hpp>
#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <optional>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>

namespace ex = beman::execution;

using smd::cps::arena_environment;
using smd::cps::chain;
using smd::cps::erasable_sender;
using smd::cps::erased_operation;
using smd::cps::erased_receiver;
using smd::cps::erased_sender;
using smd::cps::frame_arena;
using smd::cps::linear_program;
using smd::cps::literal;
using smd::cps::no_error;
using smd::cps::recording_receiver;
using smd::cps::run_program;
using smd::cps::triangle;
using smd::cps::x_environment;

namespace {

struct serious {
    static constexpr auto operator()() -> char const * {
        return "(+ (! (* x x)) (- (! (! 10)) (* x (! 3))))";
    }
};

using in_x = erased_sender<int, no_error, x_environment>;
using in_arena = erased_sender<int, no_error, arena_environment>;

constexpr auto run_literal() -> std::optional<int> {
    literal<42> sender;
    return run_program(erased_sender<int>{sender});
}

constexpr auto run_serious(int x) -> std::optional<int> {
    linear_program<serious> program;
    return run_program(in_x{program}, x_environment{x});
}

/// Completes with an error, or with 1.
struct may_fail {
    using sender_concept = ex::sender_tag;

    template <class Receiver>
    struct state {
        using operation_state_concept = ex::operation_state_tag;
        bool failing;
        Receiver receiver;
        constexpr auto start() & noexcept -> void {
            if (failing) {
                smd::cps::detail::deliver_error(std::move(receiver),
                                                std::errc::invalid_argument);
            } else {
                smd::cps::detail::deliver_value(std::move(receiver), 1);
            }
        }
    };

    bool failing;

    template <class Self, class... Env>
    static consteval auto get_completion_signatures()
        -> ex::completion_signatures<ex::set_value_t(int),
                                     ex::set_error_t(std::errc)> {
        return {};
    }
    template <class Receiver>
    constexpr auto connect(Receiver receiver) const -> state<Receiver> {
        return {failing, std::move(receiver)};
    }
};

struct either_receiver {
    using receiver_concept = ex::receiver_tag;
    int *result;
    constexpr auto set_value(int value) && noexcept -> void { *result = value; }
    constexpr auto set_error(std::errc) && noexcept -> void { *result = -1; }
};

constexpr auto run_may_fail(bool failing) -> int {
    int result = 0;
    may_fail sender{failing};
    auto operation =
        erased_sender<int, std::errc>{sender}.connect(either_receiver{&result});
    operation.start();
    return result;
}

/// A call of `triangle` through the facade that carries its own argument.
///
/// `let_value` cannot be used for this: at the vendored revision it asks its
/// receiver to accept an `exception_ptr` even when nothing can throw.
struct triangle_call {
    using sender_concept = ex::sender_tag;

    triangle<> body;

    template <class Self, class... Env>
    static consteval auto get_completion_signatures()
        -> ex::completion_signatures<ex::set_value_t(int)> {
        return {};
    }
    template <class Receiver>
    auto connect(Receiver receiver) && {
        return erased_sender<int>{body}.connect(std::move(receiver));
    }
};

/// Performs `!` by calling a function through the facade.
struct call_triangle {
    static auto operator()(int value) noexcept -> triangle_call {
        return {triangle<>{value}};
    }
};

struct perform_twice {
    static constexpr auto operator()() -> char const * {
        return "(+ (! 4) (! (! 3)))";
    }
};

} // namespace

TEST_CASE("ErasedSenderTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("ErasedSenderTest - IsASenderOfTwoWords") {
    static_assert(ex::sender<erased_sender<int>>);
    static_assert(
        std::same_as<ex::completion_signatures_of_t<erased_sender<int>>,
                     ex::completion_signatures<ex::set_value_t(int)>>);
    static_assert(sizeof(erased_sender<int>) == 2 * sizeof(void *));
    static_assert(sizeof(erased_operation) == sizeof(void *));
    static_assert(ex::operation_state<erased_operation>);
    static_assert(std::is_trivially_copyable_v<erased_sender<int>>);
    SUCCEED();
}

TEST_CASE("ErasedSenderTest - CompletionsAreAClosedSet") {
    using stops = decltype(ex::just_stopped());
    using throws = decltype(ex::just(1) | ex::then([](int v) { return v; }));
    using quiet =
        decltype(ex::just(1) | ex::then([](int v) noexcept { return v; }));
    static_assert(erasable_sender<quiet, int, no_error, ex::env<>>);
    static_assert(!erasable_sender<throws, int, no_error, ex::env<>>);
    static_assert(!erasable_sender<stops, int, no_error, ex::env<>>);
    static_assert(!erasable_sender<may_fail, int, no_error, ex::env<>>);
    static_assert(erasable_sender<may_fail, int, std::errc, ex::env<>>);
    // Something that cannot fail may stand where an error is allowed.
    static_assert(erasable_sender<quiet, int, std::errc, ex::env<>>);
    SUCCEED();
}

TEST_CASE("ErasedSenderTest - RunsInAConstantExpression") {
    static_assert(run_literal() == 42);
    static_assert(run_serious(5) == 20);
    static_assert(run_may_fail(false) == 1);
    static_assert(run_may_fail(true) == -1);
    CHECK(run_literal() == 42);
    CHECK(run_serious(5) == 20);
    CHECK(run_may_fail(false) == 1);
    CHECK(run_may_fail(true) == -1);
}

TEST_CASE("ErasedSenderTest - ComposesWithBemanAlgorithms") {
    int const offset = 100;
    auto host = ex::just(5) | ex::then([offset](int value) noexcept {
                    return value + offset;
                });
    literal<7> constant;
    auto const doubled = [](int value) noexcept { return 2 * value; };

    auto const both =
        ex::sync_wait(ex::when_all(erased_sender<int>{host} | ex::then(doubled),
                                   erased_sender<int>{constant}));
    REQUIRE(both.has_value());
    CHECK(*both == std::tuple{210, 7});
}

TEST_CASE("ErasedSenderTest - ErrorReachesABemanReceiver") {
    may_fail sender{true};
    CHECK_THROWS(ex::sync_wait(erased_sender<int, std::errc>{sender}));
}

TEST_CASE("ErasedSenderTest - UnstartedOperationGivesItsFrameBack") {
    alignas(16) std::array<std::byte, 1024> storage;
    frame_arena arena{storage};
    {
        std::optional<int> result;
        triangle<arena_environment> body{3};
        auto operation =
            in_arena{body}.connect(recording_receiver<arena_environment>{
                &result, arena_environment{arena}});
        CHECK(arena.used() > 0);
        CHECK(!result.has_value());
    }
    CHECK(arena.used() == 0);
}

TEST_CASE("ErasedSenderTest - FullArenaFallsBackToNew") {
    // Room for the frames of a few calls out of fifty.
    alignas(16) std::array<std::byte, 256> storage;
    frame_arena arena{storage};
    triangle<arena_environment> body{50};
    CHECK(run_program(in_arena{body}, arena_environment{arena}) == 1275);
    CHECK(arena.used() == 0);
}

TEST_CASE("ErasedSenderTest - LinearProgramCallsAFunction") {
    // The indexed encoding needs no change to call through the facade: a
    // call is a host sender like any other.
    using program = linear_program<perform_twice, chain::loop, call_triangle>;
    auto const result = ex::sync_wait(program{});
    REQUIRE(result.has_value());
    CHECK(std::get<0>(*result) == 10 + 21);
}
