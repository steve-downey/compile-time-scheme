// src/smd/cps/core_corpus.test.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/core_corpus.hpp>
#include <smd/cps/core_corpus.hpp> // test 2nd include OK

#include <smd/cl/conformance/corpus.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_source.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <functional>
#include <string>
#include <string_view>

using smd::cl::conformance::corpus_case;
using smd::cps::core_capacity;
using smd::cps::corpus_table;
using smd::cps::spell_supported;

TEST_CASE("CoreCorpusTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CoreCorpusTest - SpellsPositionsAsRanges") {
    auto const spell = [](std::string_view flags) consteval {
        return spell_supported(static_cast<int>(flags.size()), [&](int at) {
                   return flags[static_cast<std::size_t>(at)] == 'x';
               }) == "0-1 3 5-7";
    };
    static_assert(spell("xx.x.xxx."));
    CHECK(spell_supported(3, [](int) { return false; }).empty());
}

TEST_CASE("CoreCorpusTest - TheListIsExact") {
    // A failure prints the text that core_corpus.hpp should have.
    std::ranges::for_each(smd::cps::corpus_tables, [](corpus_table const &t) {
        INFO(t.name);
        auto const supported = [&](int position) {
            auto const program = smd::cps::elaborate_source<core_capacity{}>(
                t.cases[static_cast<std::size_t>(position)].source);
            return !program.error &&
                   smd::cps::first_unsupported(program).empty();
        };
        CHECK(spell_supported(static_cast<int>(t.cases.size()), supported) ==
              t.supported);
    });
}
