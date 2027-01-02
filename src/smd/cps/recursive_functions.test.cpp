// src/smd/cps/recursive_functions.test.cpp                           -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/recursive_functions.hpp>
#include <smd/cps/recursive_functions.hpp> // test 2nd include OK

#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/erased_sender.hpp>
#include <smd/cps/frame_arena.hpp>
#include <smd/cps/linear_program.hpp>
#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <tuple>
#include <utility>
#include <vector>

namespace ex = beman::execution;

using smd::cps::arena_environment;
using smd::cps::chain;
using smd::cps::erased_sender;
using smd::cps::frame_arena;
using smd::cps::hofstadter;
using smd::cps::hofstadter_sequence;
using smd::cps::no_error;
using smd::cps::run_program;
using smd::cps::triangle;

namespace {

template <chain Chain = chain::tail_call>
constexpr auto triangle_of(int n) -> int {
    triangle<ex::env<>, Chain> body{n};
    return run_program(erased_sender<int>{body}).value();
}

template <hofstadter_sequence Which>
constexpr auto hofstadter_of(int n) -> int {
    hofstadter<Which> body{n};
    return run_program(erased_sender<int>{body}).value();
}

constexpr auto female = hofstadter_sequence::female;
constexpr auto male = hofstadter_sequence::male;

/// Records how deep the stack is when a program completes.
struct depth_receiver {
    using receiver_concept = ex::receiver_tag;

    int *result;
    std::uintptr_t *frame;

    auto set_value(int value) && noexcept -> void {
        *result = value;
        *frame = reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0));
    }
};

/// The bytes of stack between here and the completion of @p body.
template <class Body>
auto stack_used(Body body) -> std::intptr_t {
    int result = 0;
    std::uintptr_t deepest = 0;
    auto operation =
        erased_sender<int>{body}.connect(depth_receiver{&result, &deepest});
    operation.start();
    auto const here =
        reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0));
    return static_cast<std::intptr_t>(here - deepest);
}

} // namespace

TEST_CASE("RecursiveFunctionsTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("RecursiveFunctionsTest - RecursionAgrees") {
    static_assert(triangle_of(0) == 0);
    static_assert(triangle_of(40) == 820);
    static_assert(triangle_of<chain::call>(40) == 820);
    CHECK(triangle_of(0) == 0);
    CHECK(triangle_of(40) == 820);
    CHECK(triangle_of<chain::call>(40) == 820);

    triangle<> body{40};
    auto const waited = ex::sync_wait(erased_sender<int>{body});
    REQUIRE(waited.has_value());
    CHECK(std::get<0>(*waited) == 820);
}

TEST_CASE("RecursiveFunctionsTest - MutualRecursionAgrees") {
    // F: 1 1 2 2 3 3 4 5 5, M: 0 0 1 2 2 3 4 4 5.
    static_assert(hofstadter_of<female>(0) == 1);
    static_assert(hofstadter_of<female>(5) == 3);
    static_assert(hofstadter_of<male>(0) == 0);
    static_assert(hofstadter_of<male>(5) == 3);
    CHECK(hofstadter_of<female>(5) == 3);
    CHECK(hofstadter_of<female>(8) == 5);
    CHECK(hofstadter_of<female>(20) == 13);
    CHECK(hofstadter_of<male>(5) == 3);
    CHECK(hofstadter_of<male>(20) == 12);

    hofstadter<male> body{8};
    auto const waited = ex::sync_wait(erased_sender<int>{body});
    REQUIRE(waited.has_value());
    CHECK(std::get<0>(*waited) == 5);
}

TEST_CASE("RecursiveFunctionsTest - FramesGoInTheArena") {
    std::vector<std::byte> storage(1 << 20);
    frame_arena arena{storage};
    arena_environment const env{arena};

    triangle<arena_environment> body{1000};
    CHECK(run_program(erased_sender<int, no_error, arena_environment>{body},
                      env) == 500500);
    CHECK(arena.used() == 0);

    hofstadter<male, arena_environment> other{15};
    CHECK(run_program(erased_sender<int, no_error, arena_environment>{other},
                      env) == 9);
    CHECK(arena.used() == 0);
}

TEST_CASE("RecursiveFunctionsTest - TailCallsKeepTheStackFlat") {
    CHECK(stack_used(triangle<>{10000}) == stack_used(triangle<>{10}));
    CHECK(stack_used(hofstadter<male>{20}) == stack_used(hofstadter<male>{2}));
}
