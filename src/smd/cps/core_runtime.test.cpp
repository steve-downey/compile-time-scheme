// src/smd/cps/core_runtime.test.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/core_runtime.hpp>
#include <smd/cps/core_runtime.hpp> // test 2nd include OK

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/value.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string_view>

namespace ex = beman::execution;

using smd::cl::eval::builtin_op;
using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;
using smd::cps::default_heap;
using smd::cps::get_heap;
using smd::cps::heap_environment;

namespace {

constexpr value two{value_fixnum{2}};
constexpr value three{value_fixnum{3}};

/// Applies `+` where its arguments are, and says whether the sum replaced the
/// first one.
constexpr auto adds_in_place() -> bool {
    default_heap heap;
    std::array places{two, three};
    auto const signaled =
        smd::cps::apply_in_place(builtin_op::add, places.data(), 2, heap, {});
    return !signaled && places[0] == value{value_fixnum{5}} &&
           places[1] == three;
}

/// Applies `car` to a number, and returns the diagnostic.
constexpr auto car_of_a_number() -> std::string_view {
    default_heap heap;
    std::array places{two};
    return smd::cps::apply_in_place(builtin_op::car, places.data(), 1, heap, {})
        .value();
}

} // namespace

TEST_CASE("CoreRuntimeTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CoreRuntimeTest - HeapQueryIsForwarded") {
    using environment = heap_environment<default_heap>;
    static_assert(smd::cps::supplies_heap<environment>);
    static_assert(!smd::cps::supplies_heap<ex::env<>>);
    static_assert(ex::forwarding_query(get_heap));

    default_heap heap;
    CHECK(&get_heap(environment{&heap}) == &heap);
}

TEST_CASE("CoreRuntimeTest - ArgumentsAreViewedInPlace") {
    static constexpr std::array places{two, three};
    static constexpr smd::cps::argument_view view{places.data(), 2};
    static_assert(view.size() == 2);
    static_assert(view[1] == three);
    CHECK(view.begin() == places.data());
}

TEST_CASE("CoreRuntimeTest - BuiltinsReplaceTheirFirstArgument") {
    static_assert(adds_in_place());
    CHECK(adds_in_place());
}

TEST_CASE("CoreRuntimeTest - BuiltinsReturnTheirDiagnostic") {
    static_assert(!car_of_a_number().empty());
    CHECK(!car_of_a_number().empty());
}
