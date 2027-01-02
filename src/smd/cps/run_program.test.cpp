// src/smd/cps/run_program.test.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/run_program.hpp>
#include <smd/cps/run_program.hpp> // test 2nd include OK

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <optional>

namespace {

namespace ex = beman::execution;

/// A sender that never completes, to show the driver says so.
struct silent {
    struct state {
        constexpr auto start() & noexcept -> void {}
    };
    constexpr auto connect(auto) const -> state { return {}; }
};

} // namespace

TEST_CASE("RunProgramTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("RunProgramTest - ReceiverModelsTheConcept") {
    static_assert(ex::receiver<smd::cps::recording_receiver<ex::env<>>>);
    SUCCEED();
}

TEST_CASE("RunProgramTest - ReportsAProgramThatDidNotComplete") {
    static_assert(smd::cps::run_program(silent{}) == std::nullopt);
    CHECK(smd::cps::run_program(silent{}) == std::nullopt);
}
