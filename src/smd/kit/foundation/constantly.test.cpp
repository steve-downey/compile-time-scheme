// src/smd/kit/foundation/constantly.test.cpp                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/kit/foundation/constantly.hpp>
#include <smd/kit/foundation/constantly.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <string_view>
#include <type_traits>

using smd::kit::foundation::constantly;

TEST_CASE("ConstantlyTest - HeaderIsIdempotent") { REQUIRE(true); }

// The argument's type and value are both ignored.
static_assert(constantly<int>{7}(0) == 7);
static_assert(constantly<int>{7}(std::string_view{"ignored"}) == 7);

// A call returns a copy, never a reference into the function object.
static_assert(
    std::same_as<std::invoke_result_t<constantly<int> const &, char>, int>);

namespace {

constexpr auto held_value_survives_calls() -> bool {
    constantly<std::string_view> const always{"kept"};
    return always(1) == "kept" && always('x') == "kept" &&
           always.value == "kept";
}

} // namespace

static_assert(held_value_survives_calls());

TEST_CASE("ConstantlyTest - ReturnsTheHeldValue") {
    CHECK(constantly<int>{7}(0) == 7);
    CHECK(constantly<int>{7}(std::string_view{"ignored"}) == 7);
    CHECK(held_value_survives_calls());
}
