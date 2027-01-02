// src/smd/cps/frame_arena.test.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/frame_arena.hpp>
#include <smd/cps/frame_arena.hpp> // test 2nd include OK

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>

namespace ex = beman::execution;

using smd::cps::arena_environment;
using smd::cps::frame_arena;
using smd::cps::get_frame_arena;
using smd::cps::supplies_frame_arena;

TEST_CASE("FrameArenaTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("FrameArenaTest - FramesComeBackInTheOppositeOrder") {
    alignas(16) std::array<std::byte, 64> storage;
    frame_arena arena{storage};
    CHECK(arena.used() == 0);

    void *const first = arena.allocate(5, 1);
    void *const second = arena.allocate(16, 8);
    REQUIRE(first == storage.data());
    REQUIRE(second == storage.data() + frame_arena::unit);
    CHECK(arena.used() == 2 * frame_arena::unit);

    arena.release(second, 16);
    arena.release(first, 5);
    CHECK(arena.used() == 0);
}

TEST_CASE("FrameArenaTest - FullArenaGivesNothing") {
    alignas(16) std::array<std::byte, 32> storage;
    frame_arena arena{storage};
    CHECK(arena.allocate(33, 1) == nullptr);
    CHECK(arena.used() == 0);
    CHECK(arena.allocate(32, 1) != nullptr);
    CHECK(arena.allocate(1, 1) == nullptr);
}

TEST_CASE("FrameArenaTest - OverAlignedFrameGoesElsewhere") {
    alignas(16) std::array<std::byte, 256> storage;
    frame_arena arena{storage};
    CHECK(arena.allocate(8, 2 * frame_arena::unit) == nullptr);
}

TEST_CASE("FrameArenaTest - EnvironmentOffersTheArena") {
    static_assert(supplies_frame_arena<arena_environment>);
    static_assert(!supplies_frame_arena<ex::env<>>);

    std::array<std::byte, 1> storage;
    frame_arena arena{storage};
    arena_environment const env{arena};
    CHECK(&get_frame_arena(env) == &arena);
}
