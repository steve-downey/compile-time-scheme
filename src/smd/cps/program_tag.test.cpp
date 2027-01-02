// src/smd/cps/program_tag.test.cpp                               -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/program_tag.hpp>
#include <smd/cps/program_tag.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

TEST_CASE("ProgramTagTest - HeaderIsIdempotent") { REQUIRE(true); }

namespace {

struct named {
    static constexpr auto operator()() -> char const * { return "nil"; }
};

struct stateful {
    int size;
    constexpr auto operator()() const -> char const * { return "nil"; }
};

struct silent {};

} // namespace

TEST_CASE("ProgramTagTest - TagIsAnEmptyTypeThatGivesItsSource") {
    static_assert(smd::cps::program_tag<named>);
    static_assert(smd::cps::program_tag<decltype([] { return "nil"; })>);
    static_assert(!smd::cps::program_tag<stateful>);
    static_assert(!smd::cps::program_tag<silent>);
    SUCCEED();
}
