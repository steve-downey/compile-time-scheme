// src/smd/cl/conformance/corpus.test.cpp                          -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/corpus.hpp>
#include <smd/cl/conformance/corpus.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <utility>

using smd::cl::conformance::ansi_test_adapted;
using smd::cl::conformance::satisfies;
using smd::cl::conformance::spec_derived;

namespace {
template <auto const &Table, std::size_t Index>
constexpr bool verified_base_case = [] {
    static_assert(satisfies(Table[Index]));
    return true;
}();
} // namespace
static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<ansi_test_adapted, I> && ...);
}(std::make_index_sequence<ansi_test_adapted.size()>{}));
static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<spec_derived, I> && ...);
}(std::make_index_sequence<spec_derived.size()>{}));

TEST_CASE("CorpusTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CorpusTest - AnsiTestAdapted") {
    for (auto const &c : ansi_test_adapted) {
        INFO(c.name);
        INFO(c.origin);
        CHECK(satisfies(c));
    }
}

TEST_CASE("CorpusTest - SpecDerived") {
    for (auto const &c : spec_derived) {
        INFO(c.name);
        INFO(c.origin);
        CHECK(satisfies(c));
    }
}

namespace {
// Each program gets an independent constant-evaluation budget. Growing the
// corpus must not spend one compiler-wide expression budget on every case.
template <std::size_t Index>
constexpr bool verified_function_case = [] {
    static_assert(satisfies(smd::cl::conformance::function_values[Index]));
    return true;
}();
} // namespace

static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_function_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::function_values.size()>{}));

TEST_CASE("CorpusTest - FunctionValues") {
    std::ranges::for_each(smd::cl::conformance::function_values,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.origin);
                              CHECK(satisfies(c));
                          });
}

namespace {
template <std::size_t Index>
constexpr bool verified_optional_case = [] {
    static_assert(satisfies(smd::cl::conformance::optional_rest[Index]));
    return true;
}();
} // namespace

static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_optional_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::optional_rest.size()>{}));

TEST_CASE("CorpusTest - OptionalAndRest") {
    std::ranges::for_each(smd::cl::conformance::optional_rest,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

namespace {
template <std::size_t Index>
constexpr bool verified_keyword_case = [] {
    static_assert(satisfies(smd::cl::conformance::keyword_aux[Index]));
    return true;
}();
} // namespace
static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_keyword_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::keyword_aux.size()>{}));

TEST_CASE("CorpusTest - KeywordAndAux") {
    std::ranges::for_each(smd::cl::conformance::keyword_aux, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(satisfies(c));
    });
}

namespace {
template <std::size_t Index>
constexpr bool verified_lexical_case = [] {
    static_assert(satisfies(smd::cl::conformance::lexical_bindings[Index]));
    return true;
}();
} // namespace
static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_lexical_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::lexical_bindings.size()>{}));

TEST_CASE("CorpusTest - LexicalBindings") {
    std::ranges::for_each(smd::cl::conformance::lexical_bindings,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

TEST_CASE("CorpusTest - SpecialVariables") {
    std::ranges::for_each(smd::cl::conformance::special_variables,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

namespace {
template <std::size_t Index>
constexpr bool verified_special_case = [] {
    static_assert(satisfies(smd::cl::conformance::special_variables[Index]));
    return true;
}();
} // namespace
static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_special_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::special_variables.size()>{}));

TEST_CASE("CorpusTest - HostConditionals") {
    std::ranges::for_each(smd::cl::conformance::host_conditionals,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::host_conditionals, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::host_conditionals.size()>{}));

TEST_CASE("CorpusTest - BackquoteAndGensym") {
    std::ranges::for_each(smd::cl::conformance::backquote_gensym,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::backquote_gensym, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::backquote_gensym.size()>{}));

TEST_CASE("CorpusTest - MacroFunctions") {
    std::ranges::for_each(smd::cl::conformance::macro_functions,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::macro_functions, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::macro_functions.size()>{}));
