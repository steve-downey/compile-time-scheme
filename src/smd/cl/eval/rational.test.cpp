// src/smd/cl/eval/rational.test.cpp                              -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/rational.hpp>
#include <smd/cl/eval/rational.hpp> // test 2nd include OK

#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <string_view>
#include <variant>

using smd::cl::eval::bignum;
using smd::cl::eval::gcd;
using smd::cl::eval::power;
using smd::cl::eval::rational;

namespace {

TEST_CASE("RationalTest - Bootstrap") { REQUIRE(true); }

/// Reads a decimal integer that the test knows is one.
constexpr auto big(std::string_view decimal) -> bignum {
    return bignum::parse(decimal, 10).value();
}

/// Reads a decimal rational that the test knows is one.
constexpr auto q(std::string_view spelling) -> rational {
    return rational::parse(spelling, 10).value();
}

// GCD is never negative, and takes the machine path and the bignum path to
// the same answers.
constexpr auto gcd_is_the_greatest_common_divisor() -> bool {
    return gcd(big("12"), big("18")) == big("6") &&
           gcd(big("-12"), big("18")) == big("6") &&
           gcd(big("12"), big("-18")) == big("6") &&
           gcd(big("0"), big("5")) == big("5") &&
           gcd(big("5"), big("0")) == big("5") &&
           gcd(big("0"), big("0")) == big("0") &&
           gcd(big("17"), big("5")) == big("1") &&
           gcd(big("18446744073709551615"), big("4294967295")) ==
               big("4294967295") &&
           gcd(big("340282366920938463463374607431768211456"),
               big("18446744073709551616")) == big("18446744073709551616") &&
           gcd(big("100000000000000000000000000000"),
               big("250000000000000000000000000000")) ==
               big("50000000000000000000000000000");
}

// A quotient is in lowest terms with a positive denominator, so a rational
// has one representation.
constexpr auto quotients_are_in_lowest_terms() -> bool {
    auto const half = rational::quotient(big("2"), big("4"));
    auto const flipped = rational::quotient(big("1"), big("-2"));
    auto const whole = rational::quotient(big("-6"), big("-3"));
    return half.numerator() == big("1") && half.denominator() == big("2") &&
           flipped.numerator() == big("-1") &&
           flipped.denominator() == big("2") && whole.is_integer() &&
           whole.numerator() == big("2") &&
           rational::quotient(big("0"), big("-7")) == rational{} &&
           !rational::quotient(big("0"), big("-7")).negative();
}

// Arithmetic and order are those of the values.
constexpr auto arithmetic_is_exact() -> bool {
    return q("1/2") + q("1/3") == q("5/6") && q("1/2") - q("1/2") == q("0") &&
           q("2/3") * q("3/2") == q("1") && q("1/2") / q("1/4") == q("2") &&
           -q("1/2") == q("-1/2") && q("1/3") < q("1/2") &&
           q("-1/2") < q("-1/3") && q("1/2") < q("1") &&
           q("100000000000000000001/100000000000000000000") > q("1");
}

// The reader's ratio spelling parses in any radix; a signed denominator, a
// decimal point or a zero denominator does not.
constexpr auto spellings_parse() -> bool {
    return rational::parse("10/3", 16) == q("16/3") &&
           rational::parse("-3/4", 10) == q("-3/4") &&
           rational::parse("8/4", 10) == q("2") &&
           !rational::parse("1/-2", 10) && !rational::parse("1/0", 10) &&
           !rational::parse("1./2", 10) && !rational::parse("1/2.", 10) &&
           !rational::parse("a/b", 10);
}

// A heap holds one ratio per value, so equal ratios have equal handles, and
// a rational whose denominator is one is an integer value.
constexpr auto ratios_are_interned() -> bool {
    using smd::cl::eval::detail::rational_of;
    using smd::cl::eval::detail::rational_value;
    smd::cl::eval::heap<8, 4, 1, 4, 2> store;
    auto const a = rational_value(q("1/2"), store);
    auto const b = rational_value(q("2/4"), store);
    auto const c = rational_value(q("1/3"), store);
    auto const whole = rational_value(q("4/2"), store);
    if (!a.has_value() || !b.has_value() || !c.has_value() ||
        !whole.has_value()) {
        return false;
    }
    return a.value() == b.value() && a.value() != c.value() &&
           std::holds_alternative<smd::cl::eval::value_ratio>(a.value()) &&
           whole.value() ==
               smd::cl::eval::value{smd::cl::eval::value_fixnum{2}} &&
           rational_of(c.value(), store) == q("1/3") &&
           !rational_value(q("1/5"), store).has_value();
}

// A rational's integer power is in lowest terms already, and a negative
// power is the reciprocal, with the sign kept on the numerator.
constexpr auto powers_are_exact() -> bool {
    return power(q("2/3"), 3) == q("8/27") && power(q("2/3"), -2) == q("9/4") &&
           power(q("-2"), -3) == q("-1/8") &&
           power(q("-2/3"), -3) == q("-27/8") &&
           power(q("1/2"), -10) == q("1024") && power(q("5/7"), 0) == q("1") &&
           power(q("-1"), 1000001) == q("-1");
}

static_assert(gcd_is_the_greatest_common_divisor());
static_assert(quotients_are_in_lowest_terms());
static_assert(arithmetic_is_exact());
static_assert(spellings_parse());
static_assert(ratios_are_interned());
static_assert(powers_are_exact());

} // namespace

TEST_CASE("RationalTest - Gcd") { CHECK(gcd_is_the_greatest_common_divisor()); }

TEST_CASE("RationalTest - LowestTerms") {
    CHECK(quotients_are_in_lowest_terms());
}

TEST_CASE("RationalTest - Arithmetic") { CHECK(arithmetic_is_exact()); }

TEST_CASE("RationalTest - Spellings") { CHECK(spellings_parse()); }

TEST_CASE("RationalTest - Interning") { CHECK(ratios_are_interned()); }

TEST_CASE("RationalTest - Powers") { CHECK(powers_are_exact()); }
