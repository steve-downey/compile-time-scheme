// src/smd/cl/conformance/corpus_slice.test.cpp                     -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Compile-time verification of one slice of one corpus table.
//
// CMake compiles this file once per slice, defining SMD_CL_CORPUS_TABLE,
// SMD_CL_CORPUS_SLICE_FIRST, SMD_CL_CORPUS_SLICE_SIZE and
// SMD_CL_CORPUS_SLICE_LIMIT.  GCC releases none of the memory a constant
// evaluation uses until the translation unit ends, and a case can cost a few
// hundred megabytes, so the whole corpus in one translation unit needs more
// memory than a CI runner has.  The run-time checks of every table stay in
// corpus.test.cpp.

#include <smd/cl/conformance/corpus.hpp>
#include <smd/cl/conformance/corpus.hpp> // test 2nd include OK

#include <algorithm>
#include <cstddef>
#include <utility>

namespace {
namespace corpus = smd::cl::conformance;

constexpr auto const &table = corpus::SMD_CL_CORPUS_TABLE;

constexpr std::size_t first = SMD_CL_CORPUS_SLICE_FIRST;
constexpr std::size_t last =
    std::min<std::size_t>(first + SMD_CL_CORPUS_SLICE_SIZE, table.size());

// The slices CMake makes must cover the table.
static_assert(table.size() <= SMD_CL_CORPUS_SLICE_LIMIT,
              "add a slice in src/smd/cl/conformance/CMakeLists.txt");

// Each case gets its own constant-evaluation budget.
template <std::size_t Index>
constexpr bool verified_case = [] {
    static_assert(corpus::satisfies(table[Index]));
    return true;
}();
} // namespace

// A slice past the end of the table is empty, and checks nothing.
static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_case<first + I> && ...);
}(std::make_index_sequence<(first < last ? last - first : 0)>{}));
