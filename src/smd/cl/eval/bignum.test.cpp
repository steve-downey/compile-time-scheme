// src/smd/cl/eval/bignum.test.cpp                                -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/bignum.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <compare>
#include <limits>
#include <optional>
#include <ranges>
#include <string_view>
#include <vector>

using smd::cl::eval::bignum;
using smd::cl::eval::bignum_digit;
using smd::cl::eval::truncate_divide;

namespace {

TEST_CASE("BignumTest - Bootstrap") { REQUIRE(true); }

/// Reads a decimal spelling that the test knows is an integer.
constexpr auto big(std::string_view decimal) -> bignum {
    return bignum::parse(decimal, 10).value();
}

/// Integers on both sides of every boundary the arithmetic has: zero, one
/// digit, the fixnum range, two digits, and the `long long` range.
constexpr std::array<std::string_view, 14> samples{
    "0",
    "1",
    "-1",
    "7",
    "-12",
    "2147483647",
    "-2147483648",
    "2147483648",
    "4294967295",
    "4294967296",
    "-18446744073709551616",
    "9223372036854775807",
    "-9223372036854775808",
    "340282366920938463463374607431768211457"};

/// Applies @p law to every pair of samples.
template <class Law>
constexpr auto for_all_pairs(Law law) -> bool {
    auto const numbers =
        samples | std::views::transform(big) | std::ranges::to<std::vector>();
    return std::ranges::all_of(std::views::cartesian_product(numbers, numbers),
                               [law](auto const &pair) {
                                   auto const &[a, b] = pair;
                                   return law(a, b);
                               });
}

// ------------------------------------------------------------------
// Laws: the integers are a commutative ring, ordered, and division
// is Euclid's
// ------------------------------------------------------------------

constexpr auto addition_is_a_commutative_group() -> bool {
    return for_all_pairs([](bignum const &a, bignum const &b) {
        return a + b == b + a && a + bignum{} == a && a + -a == bignum{} &&
               (a + b) - b == a;
    });
}

constexpr auto multiplication_commutes_and_distributes() -> bool {
    return for_all_pairs([](bignum const &a, bignum const &b) {
        bignum const c{-3};
        return a * b == b * a && a * bignum{1} == a &&
               a * bignum{} == bignum{} && (a + b) * c == a * c + b * c &&
               (a * b) * c == a * (b * c);
    });
}

constexpr auto order_agrees_with_subtraction() -> bool {
    return for_all_pairs([](bignum const &a, bignum const &b) {
        auto const difference = a - b;
        auto const sign = difference.is_zero() ? std::strong_ordering::equal
                          : difference.negative()
                              ? std::strong_ordering::less
                              : std::strong_ordering::greater;
        return (a <=> b) == sign && (a == b) == difference.is_zero();
    });
}

constexpr auto division_is_truncating_and_exact() -> bool {
    return for_all_pairs([](bignum const &a, bignum const &b) {
        if (b.is_zero()) {
            return true;
        }
        auto const [quotient, remainder] = truncate_divide(a, b);
        auto const magnitude = [](bignum const &n) {
            return n.negative() ? -n : n;
        };
        return quotient * b + remainder == a &&
               magnitude(remainder) < magnitude(b) &&
               (remainder.is_zero() || remainder.negative() == a.negative());
    });
}

constexpr auto decimal_reads_back() -> bool {
    return std::ranges::all_of(samples, [](std::string_view text) {
        return big(text).decimal() == text;
    });
}

// ------------------------------------------------------------------
// Representation
// ------------------------------------------------------------------

constexpr auto zero_has_one_representation() -> bool {
    std::array<bignum_digit, 3> const zeros{};
    return bignum::from_digits(true, zeros) == bignum{} &&
           !(-bignum{}).negative() && bignum{} - bignum{} == bignum{} &&
           big("-0") == bignum{} && big("0").magnitude().empty();
}

constexpr auto magnitudes_are_trimmed() -> bool {
    std::array<bignum_digit, 3> const padded{5, 0, 0};
    return bignum::from_digits(false, padded) == bignum{5} &&
           bignum::from_digits(false, padded).magnitude().size() == 1 &&
           (big("4294967296") - bignum{1}).magnitude().size() == 1;
}

constexpr auto the_fixnum_range_is_exact() -> bool {
    return big("2147483647").to_fixnum() == 2147483647 &&
           big("-2147483648").to_fixnum() == std::numeric_limits<int>::min() &&
           !big("2147483648").to_fixnum() && !big("-2147483649").to_fixnum() &&
           !big("4294967296").to_fixnum() && bignum{}.to_fixnum() == 0;
}

constexpr auto long_long_extremes_convert() -> bool {
    return bignum{std::numeric_limits<long long>::min()} ==
               big("-9223372036854775808") &&
           bignum{std::numeric_limits<long long>::max()} ==
               big("9223372036854775807");
}

// ------------------------------------------------------------------
// Reading
// ------------------------------------------------------------------

constexpr auto spellings_are_read_in_their_radix() -> bool {
    return bignum::parse("ff", 16) == bignum{255} &&
           bignum::parse("-101", 2) == bignum{-5} &&
           bignum::parse("+Z", 36) == bignum{35} &&
           bignum::parse("12.", 10) == bignum{12} &&
           bignum::parse("10000000000000000", 16) ==
               big("18446744073709551616");
}

constexpr auto non_integers_are_not_read() -> bool {
    return !bignum::parse("", 10) && !bignum::parse("-", 10) &&
           !bignum::parse("12a", 10) && !bignum::parse("2", 2) &&
           !bignum::parse("12.", 16) && !bignum::parse("1.5", 10);
}

// ------------------------------------------------------------------
// Arithmetic past one digit
// ------------------------------------------------------------------

constexpr auto products_carry_across_digits() -> bool {
    auto const two_to_64 = big("18446744073709551616");
    return big("4294967296") * big("4294967296") == two_to_64 &&
           big("4294967295") * big("4294967295") ==
               big("18446744065119617025") &&
           (two_to_64 * two_to_64).decimal() ==
               "340282366920938463463374607431768211456" &&
           big("99999999999999999999") + bignum{1} ==
               big("100000000000000000000");
}

constexpr auto long_division_uses_every_bit() -> bool {
    auto const [quotient, remainder] =
        truncate_divide(big("340282366920938463463374607431768211457"),
                        big("18446744073709551616"));
    auto const [q2, r2] =
        truncate_divide(big("-100000000000000000000"), big("7"));
    return quotient == big("18446744073709551616") && remainder == bignum{1} &&
           q2 == big("-14285714285714285714") && r2 == bignum{-2};
}

constexpr auto parity_is_the_lowest_bit() -> bool {
    return big("18446744073709551617").is_odd() &&
           !big("18446744073709551616").is_odd() && !bignum{}.is_odd() &&
           bignum{-3}.is_odd();
}

} // namespace

static_assert(addition_is_a_commutative_group());
static_assert(multiplication_commutes_and_distributes());
static_assert(order_agrees_with_subtraction());
static_assert(division_is_truncating_and_exact());
static_assert(decimal_reads_back());
static_assert(zero_has_one_representation());
static_assert(magnitudes_are_trimmed());
static_assert(the_fixnum_range_is_exact());
static_assert(long_long_extremes_convert());
static_assert(spellings_are_read_in_their_radix());
static_assert(non_integers_are_not_read());
static_assert(products_carry_across_digits());
static_assert(long_division_uses_every_bit());
static_assert(parity_is_the_lowest_bit());

TEST_CASE("BignumTest - Laws") {
    CHECK(addition_is_a_commutative_group());
    CHECK(multiplication_commutes_and_distributes());
    CHECK(order_agrees_with_subtraction());
    CHECK(division_is_truncating_and_exact());
    CHECK(decimal_reads_back());
}

TEST_CASE("BignumTest - Representation") {
    CHECK(zero_has_one_representation());
    CHECK(magnitudes_are_trimmed());
    CHECK(the_fixnum_range_is_exact());
    CHECK(long_long_extremes_convert());
}

TEST_CASE("BignumTest - Reading") {
    CHECK(spellings_are_read_in_their_radix());
    CHECK(non_integers_are_not_read());
}

TEST_CASE("BignumTest - Arithmetic") {
    CHECK(products_carry_across_digits());
    CHECK(long_division_uses_every_bit());
    CHECK(parity_is_the_lowest_bit());
}
