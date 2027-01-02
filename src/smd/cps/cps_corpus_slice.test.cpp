// src/smd/cps/cps_corpus_slice.test.cpp                              -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The machine as the oracle for the two encodings of a program's
// continuation-passing form, on some of the corpus entries that the compiler
// supports.
//
// CMake compiles this file once for each slice, with the definitions that
// core_corpus_slice.test.cpp has. Half a minute and 2 GB of each compile are
// for the machine and the headers, so a slice here is four times as long.

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cps/chain.hpp>
#include <smd/cps/core_corpus.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_runtime.hpp>
#include <smd/cps/cps_program.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

namespace {

using smd::cps::chain;
using smd::cps::corpus_program;
using smd::cps::cps_program;
using smd::cps::cut;
using smd::cps::entering;
using smd::cps::is_costly;
using smd::cps::same_outcome;
using smd::cps::supported_entries;

constexpr int first = SMD_CPS_SLICE_FIRST;
constexpr int last = std::min<int>(first + SMD_CPS_SLICE_SIZE,
                                   static_cast<int>(supported_entries.size()));

static_assert(supported_entries.size() <= SMD_CPS_SLICE_LIMIT,
              "add a slice in src/smd/cps/CMakeLists.txt");

/// So many entries are run in a static_assert too. The conversion and the
/// encodings are the same code for every entry, and core_corpus_slice.test.cpp
/// has shown that the builtins are.
constexpr int constant_entries = 32;

/// What the compiled program @p Entry completes with.
template <int Entry, entering Entering, chain Chain, cut Cut>
constexpr auto run_compiled() -> std::optional<smd::cl::eval::outcome> {
    smd::cps::default_heap heap;
    return run_core_program(
        cps_program<corpus_program<Entry>, Entering, Chain, Cut>{}, heap);
}

/// What the machine completes with.
template <int Entry>
constexpr auto run_machine() -> smd::cl::eval::outcome {
    return smd::cl::conformance::evaluate_program(corpus_program<Entry>{}())
        .how;
}

/// Whether the encoding agrees with the machine in a constant expression.
template <int Entry, entering Entering>
constexpr bool agrees =
    same_outcome(*run_compiled<Entry, Entering, chain::loop, cut::signals>(),
                 run_machine<Entry>());

/// Checks every way of running the program @p Entry with one encoding.
template <int Entry, entering Entering>
auto check_encoding(smd::cl::eval::outcome const &expected) -> void {
    if constexpr (Entry < constant_entries) {
        static_assert(agrees<Entry, Entering>);
    }
    CHECK(same_outcome(
        *run_compiled<Entry, Entering, chain::loop, cut::suspensions>(),
        expected));
    CHECK(same_outcome(
        *run_compiled<Entry, Entering, chain::loop, cut::signals>(), expected));
    CHECK(same_outcome(
        *run_compiled<Entry, Entering, chain::tail_call, cut::signals>(),
        expected));
}

template <int Entry>
auto check_entry() -> void {
    if constexpr (is_costly(supported_entries[Entry]->name) ==
                  SMD_CPS_SLICE_COSTLY) {
        INFO(supported_entries[Entry]->name);
        INFO(supported_entries[Entry]->source);
        auto const expected = run_machine<Entry>();
        check_encoding<Entry, entering::indexed>(expected);
        check_encoding<Entry, entering::erased>(expected);
    }
}

} // namespace

TEST_CASE("CpsCorpusTest - " +
          (SMD_CPS_SLICE_COSTLY
               ? std::string("CostlyEntries")
               : "EntriesFrom" + std::to_string(SMD_CPS_SLICE_FIRST)) +
          "AgreeWithTheMachine") {
    []<int... Offset>(std::integer_sequence<int, Offset...>) {
        (check_entry<first + Offset>(), ...);
    }(std::make_integer_sequence<int, std::max(0, last - first)>{});
}
