// src/smd/cps/compile_program.test.cpp                               -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/compile_program.hpp>
#include <smd/cps/compile_program.hpp> // test 2nd include OK

#include <smd/cps/instructions.hpp>
#include <smd/cps/operation.hpp>
#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <string_view>
#include <tuple>
#include <type_traits>

namespace ex = beman::execution;

using smd::cps::binary;
using smd::cps::compile_error;
using smd::cps::compile_program;
using smd::cps::literal;
using smd::cps::operation;
using smd::cps::run_program;
using smd::cps::variable;
using smd::cps::x_environment;

namespace {

using constant = [:compile_program("-7"):];
using closed = [:compile_program("(+ (* 2 5) (- 10 -3))"):];
using open = [:compile_program("(+ (* x x) (- 10 3))"):];

consteval auto is_rejected_with(std::string_view source,
                                std::string_view message) -> bool {
    try {
        static_cast<void>(compile_program(source));
    } catch (compile_error const &error) {
        return error.what() == message;
    }
    return false;
}

} // namespace

TEST_CASE("CompileProgramTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CompileProgramTest - ProgramIsATypeBuiltFromTheInstructions") {
    static_assert(std::same_as<constant, literal<-7>>);
    static_assert(
        std::same_as<
            open,
            binary<operation::add,
                   binary<operation::multiply, variable, variable>,
                   binary<operation::subtract, literal<10>, literal<3>>>>);
    SUCCEED();
}

TEST_CASE("CompileProgramTest - ProgramIsAnEmptySender") {
    static_assert(std::is_empty_v<constant>);
    static_assert(std::is_empty_v<closed>);
    static_assert(std::is_empty_v<open>);
    static_assert(ex::sender<closed>);
    static_assert(ex::sender<open>);
    SUCCEED();
}

TEST_CASE("CompileProgramTest - ClosedProgramRuns") {
    static_assert(run_program(constant{}) == -7);
    static_assert(run_program(closed{}) == 23);

    CHECK(run_program(constant{}) == -7);
    CHECK(run_program(closed{}) == 23);

    auto const waited = ex::sync_wait(closed{});
    REQUIRE(waited.has_value());
    CHECK(std::get<0>(*waited) == 23);
}

TEST_CASE("CompileProgramTest - FreeVariableComesFromTheEnvironment") {
    static_assert(run_program(open{}, x_environment{5}) == 32);
    static_assert(run_program(open{}, x_environment{-1}) == 8);

    CHECK(run_program(open{}, x_environment{5}) == 32);
    CHECK(run_program(open{}, x_environment{-1}) == 8);

    auto const waited = ex::sync_wait(ex::write_env(open{}, x_environment{5}));
    REQUIRE(waited.has_value());
    CHECK(std::get<0>(*waited) == 32);
}

TEST_CASE("CompileProgramTest - ProgramsComposeWithBemanAlgorithms") {
    auto const doubled = [](int value) { return value * 2; };

    auto const waited =
        ex::sync_wait(ex::when_all(closed{}, closed{} | ex::then(doubled)));
    REQUIRE(waited.has_value());
    CHECK(*waited == std::tuple{23, 46});

    // The query reaches the program through `when_all` and `then`.
    auto const shared = ex::sync_wait(ex::write_env(
        ex::when_all(open{}, open{} | ex::then(doubled)), x_environment{5}));
    REQUIRE(shared.has_value());
    CHECK(*shared == std::tuple{32, 64});
}

TEST_CASE("CompileProgramTest - MalformedSourceIsRejected") {
    static_assert(
        is_rejected_with("(+ 1\n   (? x 2))",
                         "line 2, column 5: expected an operator: +, - or *"));
    SUCCEED();
}
