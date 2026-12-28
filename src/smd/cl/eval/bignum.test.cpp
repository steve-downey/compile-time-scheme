// src/smd/cl/eval/bignum.test.cpp                                -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/bignum.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <compare>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <string_view>
#include <vector>

using smd::cl::eval::arithmetic_shift;
using smd::cl::eval::bignum;
using smd::cl::eval::bignum_digit;
using smd::cl::eval::bitwise;
using smd::cl::eval::integer_length;
using smd::cl::eval::isqrt;
using smd::cl::eval::logbitp;
using smd::cl::eval::logcount;
using smd::cl::eval::logical;
using smd::cl::eval::lognot;
using smd::cl::eval::power;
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

// The bitwise operations agree with C++'s on two's complement `long long`,
// for small integers of both signs, where C++ defines them.
constexpr auto bitwise_agrees_with_twos_complement() -> bool {
    std::array const samples{0LL,           1LL,         -1LL,  5LL,
                             -6LL,          12LL,        -13LL, 4294967295LL,
                             -4294967296LL, 4294967296LL};
    auto const agrees = [](long long a, long long b) {
        bignum const x{a};
        bignum const y{b};
        return logical(bitwise::and_, x, y) == bignum{a & b} &&
               logical(bitwise::ior, x, y) == bignum{a | b} &&
               logical(bitwise::xor_, x, y) == bignum{a ^ b} &&
               logical(bitwise::eqv, x, y) == bignum{~(a ^ b)} &&
               lognot(x) == bignum{~a};
    };
    return std::ranges::all_of(samples, [&](long long a) {
        return std::ranges::all_of(samples,
                                   [&](long long b) { return agrees(a, b); });
    });
}

// Past 64 bits: -2^70 is ones from bit 70 up, so it keeps 2^70 and a low
// mask of it keeps nothing, and a word-wide borrow reaches every digit.
constexpr auto bitwise_spans_digits() -> bool {
    auto const two_70 = arithmetic_shift(bignum{1}, 70);
    auto const minus_two_70 = -two_70;
    return logical(bitwise::and_, minus_two_70, two_70) == two_70 &&
           logical(bitwise::and_, minus_two_70, two_70 - bignum{1}) ==
               bignum{} &&
           logical(bitwise::ior, minus_two_70, bignum{1}) ==
               minus_two_70 + bignum{1} &&
           logical(bitwise::xor_, two_70, two_70) == bignum{} &&
           logical(bitwise::and_, bignum{1} - arithmetic_shift(bignum{1}, 80),
                   bignum{255}) == bignum{1};
}

// INTEGER-LENGTH and LOGCOUNT read a negative integer's complement.
constexpr auto lengths_and_counts() -> bool {
    auto const two_100 = arithmetic_shift(bignum{1}, 100);
    return integer_length(bignum{}) == 0 && integer_length(bignum{-1}) == 0 &&
           integer_length(bignum{8}) == 4 && integer_length(bignum{-8}) == 3 &&
           integer_length(bignum{-9}) == 4 && integer_length(two_100) == 101 &&
           integer_length(-two_100) == 100 && logcount(bignum{13}) == 3 &&
           logcount(bignum{-13}) == 2 && logcount(bignum{-1}) == 0 &&
           logcount(two_100 - bignum{1}) == 100 && logcount(-two_100) == 100;
}

// Above its magnitude, a negative integer's bits are ones.
constexpr auto bits_of_both_signs() -> bool {
    auto const two_70 = arithmetic_shift(bignum{1}, 70);
    return logbitp(2, bignum{6}) && !logbitp(0, bignum{6}) &&
           !logbitp(1000, bignum{5}) && logbitp(1000, bignum{-1}) &&
           !logbitp(0, bignum{-2}) && logbitp(70, two_70) &&
           logbitp(70, -two_70) && !logbitp(69, -two_70);
}

// A shift up is a product with a power of two, and a shift down is a floor
// division by one, for either sign, whole digits and part digits alike.
constexpr auto shifts_multiply_and_floor() -> bool {
    auto const floor_shift = [](long long n, int bits) {
        long long const divisor = 1LL << bits;
        long long const quotient = n / divisor;
        return n % divisor != 0 && n < 0 ? quotient - 1 : quotient;
    };
    std::array const samples{0LL,    1LL,     -1LL,         5LL,          -5LL,
                             1024LL, -1023LL, 4294967296LL, -4294967297LL};
    std::array const counts{0, 1, 3, 31, 32, 33};
    return std::ranges::all_of(samples, [&](long long n) {
        return std::ranges::all_of(counts,
                                   [&](int c) {
                                       return arithmetic_shift(bignum{n}, -c) ==
                                              bignum{floor_shift(n, c)};
                                   }) &&
               arithmetic_shift(bignum{n}, 64) ==
                   bignum{n} * arithmetic_shift(bignum{1}, 64) &&
               arithmetic_shift(bignum{n}, 7) == bignum{n} * bignum{128};
    });
}

// The root's square is no more than the number, and the next integer's is
// more.
constexpr auto square_roots_are_floors() -> bool {
    auto const ten_40 = power(bignum{10}, 40);
    auto const is_root = [](bignum const &n) {
        auto const r = isqrt(n);
        auto const next = r + bignum{1};
        return r * r <= n && next * next > n;
    };
    return isqrt(bignum{}) == bignum{} && isqrt(bignum{143}) == bignum{11} &&
           isqrt(bignum{144}) == bignum{12} &&
           isqrt(ten_40) == power(bignum{10}, 20) &&
           is_root(ten_40 - bignum{1}) && is_root(bignum{2147483647}) &&
           is_root(arithmetic_shift(bignum{1}, 99));
}

// Repeated squaring agrees with repeated multiplication.
constexpr auto powers_are_repeated_products() -> bool {
    auto const product = [](bignum const &base, int times) {
        return std::ranges::fold_left(std::views::repeat(base, times),
                                      bignum{1}, std::multiplies<>{});
    };
    return power(bignum{5}, 0) == bignum{1} &&
           power(bignum{0}, 0) == bignum{1} &&
           power(bignum{-2}, 3) == bignum{-8} &&
           power(bignum{3}, 100) == product(bignum{3}, 100) &&
           power(bignum{-7}, 21) == product(bignum{-7}, 21);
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
static_assert(bitwise_agrees_with_twos_complement());
static_assert(bitwise_spans_digits());
static_assert(lengths_and_counts());
static_assert(bits_of_both_signs());
static_assert(shifts_multiply_and_floor());
static_assert(square_roots_are_floors());
static_assert(powers_are_repeated_products());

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

TEST_CASE("BignumTest - IntegerFunctions") {
    CHECK(bitwise_agrees_with_twos_complement());
    CHECK(bitwise_spans_digits());
    CHECK(lengths_and_counts());
    CHECK(bits_of_both_signs());
    CHECK(shifts_multiply_and_floor());
    CHECK(square_roots_are_floors());
    CHECK(powers_are_repeated_products());
}
