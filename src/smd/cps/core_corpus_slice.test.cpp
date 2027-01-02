// src/smd/cps/core_corpus_slice.test.cpp                             -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The machine as the oracle for some of the corpus entries that the compiler
// supports: each is run by the machine and as a compiled program, in a
// static_assert and at runtime.
//
// CMake compiles this file once for each slice, defining SMD_CPS_SLICE_FIRST,
// SMD_CPS_SLICE_SIZE and SMD_CPS_SLICE_LIMIT. GCC keeps the memory of every
// constant evaluation until the translation unit ends. SMD_CPS_SLICE_COSTLY
// is false for a slice, which leaves out the few entries that do not fit the
// compiler's default limits, and true for the one more unit that takes only
// those.

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cps/chain.hpp>
#include <smd/cps/core_corpus.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_program.hpp>
#include <smd/cps/core_runtime.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace {

using smd::cl::conformance::evaluate_program;
using smd::cps::chain;
using smd::cps::core_program;
using smd::cps::corpus_program;
using smd::cps::cut;
using smd::cps::same_outcome;
using smd::cps::supported_entries;

constexpr int first = SMD_CPS_SLICE_FIRST;
constexpr int last = std::min<int>(first + SMD_CPS_SLICE_SIZE,
                                   static_cast<int>(supported_entries.size()));

static_assert(supported_entries.size() <= SMD_CPS_SLICE_LIMIT,
              "add a slice in src/smd/cps/CMakeLists.txt");

/// What the compiled program @p Entry completes with.
template <int Entry, chain Chain, cut Cut>
constexpr auto run_compiled() -> std::optional<smd::cl::eval::outcome> {
    smd::cps::default_heap heap;
    return run_core_program(core_program<corpus_program<Entry>, Chain, Cut>{},
                            heap);
}

/// What the machine completes with.
template <int Entry>
constexpr auto run_machine() -> smd::cl::eval::outcome {
    return evaluate_program(corpus_program<Entry>{}()).how;
}

/// Whether an entry takes more than the compiler's default budget for one
/// constant evaluation: the square root of a large integer, functions of a
/// float that need many digits, and floats near the smallest, for which one
/// literal is enough.
constexpr auto is_costly(std::string_view name) -> bool {
    constexpr std::array<std::string_view, 20> costly{
        "isqrt.bignum",
        "isqrt.bignum-below",
        "minusp.tiny-double",
        "float.narrow-underflow",
        "sqrt.subnormal",
        "exp.subnormal-double",
        "exp.least-double",
        "log.subnormal",
        "sin.tiny",
        "sin.subnormal",
        "cos.subnormal",
        "asin.subnormal",
        "atan.underflow",
        "atan.negative-underflow",
        "atan.subnormal",
        "sinh.subnormal",
        "tanh.subnormal",
        "scale-float.double-truncates",
        "float-digits.subnormal",
        "float-precision.subnormal",
    };
    return std::ranges::contains(costly, name);
}

/// Whether this translation unit is the one that takes an entry.
template <int Entry>
constexpr bool is_checked_here =
    is_costly(supported_entries[Entry]->name) == SMD_CPS_SLICE_COSTLY;

// Each entry has a budget for constant evaluation of its own. Only the
// default encoding runs here, for the sake of the time that this takes;
// core_program.test.cpp runs all of them.
template <int Entry>
constexpr bool agrees = [] {
    constexpr auto expected = run_machine<Entry>();
    static_assert(same_outcome(
        *run_compiled<Entry, chain::loop, cut::suspensions>(), expected));
    return true;
}();

template <int Entry>
    requires(!is_checked_here<Entry>)
auto check_entry() -> void {}

template <int Entry>
    requires is_checked_here<Entry>
auto check_entry() -> void {
    static_assert(agrees<Entry>);
    INFO(supported_entries[Entry]->name);
    INFO(supported_entries[Entry]->source);
    auto const expected = run_machine<Entry>();
    CHECK(same_outcome(*run_compiled<Entry, chain::loop, cut::suspensions>(),
                       expected));
    CHECK(same_outcome(
        *run_compiled<Entry, chain::tail_call, cut::suspensions>(), expected));
    CHECK(same_outcome(*run_compiled<Entry, chain::loop, cut::signals>(),
                       expected));
    CHECK(same_outcome(*run_compiled<Entry, chain::tail_call, cut::signals>(),
                       expected));
}

} // namespace

TEST_CASE("CoreCorpusTest - " +
          (SMD_CPS_SLICE_COSTLY
               ? std::string("CostlyEntries")
               : "EntriesFrom" + std::to_string(SMD_CPS_SLICE_FIRST)) +
          "AgreeWithTheMachine") {
    []<int... Offset>(std::integer_sequence<int, Offset...>) {
        (check_entry<first + Offset>(), ...);
    }(std::make_integer_sequence<int, std::max(0, last - first)>{});
}
