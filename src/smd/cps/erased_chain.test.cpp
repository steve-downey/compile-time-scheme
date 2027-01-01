// src/smd/cps/erased_chain.test.cpp                                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/erased_chain.hpp>
#include <smd/cps/erased_chain.hpp> // test 2nd include OK

#include <smd/cps/linear_program.hpp>
#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

using smd::cps::chain;
using smd::cps::erased_chain;
using smd::cps::run_program;

TEST_CASE("ErasedChainTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("ErasedChainTest - RunsUnderEveryChaining") {
    static_assert(run_program(erased_chain<20, chain::call>{7}) == 7);
    static_assert(run_program(erased_chain<20, chain::tail_call>{7}) == 7);
    static_assert(run_program(erased_chain<20, chain::loop>{7}) == 7);
    CHECK(run_program(erased_chain<20, chain::call>{7}) == 7);
    CHECK(run_program(erased_chain<20, chain::tail_call>{7}) == 7);
    CHECK(run_program(erased_chain<20, chain::loop>{7}) == 7);
}

TEST_CASE("ErasedChainTest - FiveThousandTermsRunInAConstantExpression") {
    // The length of linear_chain.test.cpp, at the compiler's default limits.
    // The handshake with the loop is what makes it possible: by calls the
    // longest is 100 terms, where `-fconstexpr-depth` stops it.
    static_assert(run_program(erased_chain<5000, chain::loop>{7}) == 7);
    SUCCEED();
}
