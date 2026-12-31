// src/smd/cl/eval/floating.test.cpp                              -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/floating.hpp>
#include <smd/cl/eval/floating.hpp> // test 2nd include OK

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/rational.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>

using smd::cl::eval::combine;
using smd::cl::eval::convert;
using smd::cl::eval::exact;
using smd::cl::eval::float_format;
using smd::cl::eval::float_operation;
using smd::cl::eval::float_power;
using smd::cl::eval::float_spelling;
using smd::cl::eval::float_trap;
using smd::cl::eval::floating;
using smd::cl::eval::parse_float;
using smd::cl::eval::rational;
using smd::cl::eval::rationalize;

namespace {

TEST_CASE("FloatingTest - Bootstrap") { REQUIRE(true); }

/// Reads a float literal that the test knows is in range.
constexpr auto f(std::string_view spelling) -> floating {
    return parse_float(spelling).value();
}

/// Reads a decimal rational that the test knows is one.
constexpr auto q(std::string_view spelling) -> rational {
    return rational::parse(spelling, 10).value();
}

/// Returns true if @p spelling is too large for its format.
constexpr auto overflows(std::string_view spelling) -> bool {
    auto const read = parse_float(spelling);
    return !read.has_value() && read.error() == float_trap::overflow;
}

// A literal is the float nearest its decimal value, in the format its
// exponent marker names, and the extremes of each format read exactly.
constexpr auto literals_round_to_nearest() -> bool {
    return f("0.1").bits() == 0x3dcccccdU &&
           f("0.1d0").bits() == 0x3fb999999999999aULL &&
           f("0.1D0").format() == float_format::double_ &&
           f("1.5L0").format() == float_format::double_ &&
           f("1.5S0").format() == float_format::single &&
           f("1.5F0").format() == float_format::single &&
           f(".5").as_double() == 0.5 && f("-.5E-1").as_single() == -0.05F &&
           f("+1.5E+1").as_double() == 15.0 && f("1.E5").as_double() == 1e5 &&
           f("3.4028235E38").bits() == 0x7f7fffffU &&
           f("1.7976931348623157D308").bits() == 0x7fefffffffffffffULL &&
           f("1.4E-45").bits() == 1U && f("4.9D-324").bits() == 1U &&
           f("1E-50").bits() == 0U && f("-1E-50").bits() == 0x80000000U &&
           f("-0.0").bits() == 0x80000000U && f("0.0D0").bits() == 0U &&
           overflows("1E39") && overflows("3.4028236E38") &&
           overflows("1.7976931348623159D308") && overflows("1E1000000000");
}
static_assert(literals_round_to_nearest());

// A float's exact value is its significand times a power of two, and the
// nearest float to that rational is the float again.
constexpr auto exact_values_round_trip() -> bool {
    auto const back = [](floating const &x) {
        auto const r = smd::cl::eval::round_to_float(exact(x), x.format());
        return r.has_value() && *r == x;
    };
    return exact(f("0.1")) == q("13421773/134217728") &&
           exact(f("1.5D0")) == q("3/2") && exact(f("-0.0")) == rational{} &&
           exact(f("1E10")) == q("10000000000") && back(f("0.1")) &&
           back(f("1.4E-45")) && back(f("3.4028235E38")) &&
           back(f("-2.5D-310")) && back(f("1.7976931348623157D308"));
}
static_assert(exact_values_round_trip());

// Rounding a rational is to nearest, ties to even, at every scale.
constexpr auto rationals_round_ties_to_even() -> bool {
    auto const single = [](std::string_view r) {
        return smd::cl::eval::round_to_float(q(r), float_format::single)
            .value();
    };
    return single("16777217").as_double() == 16777216.0 &&
           single("16777219").as_double() == 16777220.0 &&
           single("1/3").bits() == f("0.33333334").bits() &&
           smd::cl::eval::round_to_float(q("9007199254740993"),
                                         float_format::double_)
                   .value()
                   .as_double() == 9007199254740992.0;
}
static_assert(rationals_round_ties_to_even());

// Arithmetic rounds once, by C++'s arithmetic inside the range and exactly
// at its edges, and an overflow or a zero divisor is a trap, never an
// infinity.
constexpr auto arithmetic_traps_at_the_edges() -> bool {
    auto const trap = [](float_operation op, floating const &a,
                         floating const &b, float_trap expected) {
        auto const r = combine(op, a, b);
        return !r.has_value() && r.error() == expected;
    };
    auto const max_double = f("1.7976931348623157D308");
    return combine(float_operation::add, f("0.1"), f("0.2")).value() ==
               f("0.3") &&
           combine(float_operation::add, f("0.1D0"), f("0.2D0")).value() !=
               f("0.3D0") &&
           trap(float_operation::multiply, f("1E38"), f("10.0"),
                float_trap::overflow) &&
           trap(float_operation::multiply, f("1E20"), f("1E20"),
                float_trap::overflow) &&
           trap(float_operation::add, max_double, max_double,
                float_trap::overflow) &&
           combine(float_operation::subtract, max_double, max_double)
                   .value()
                   .bits() == 0U &&
           combine(float_operation::subtract, -max_double, f("1.0D0"))
                   .value() == -max_double &&
           trap(float_operation::divide, f("1.0"), f("0.0"),
                float_trap::division_by_zero) &&
           trap(float_operation::divide, f("0.0"), f("-0.0"),
                float_trap::invalid_operation) &&
           trap(float_operation::divide, f("1E30"), f("1E-30"),
                float_trap::overflow) &&
           combine(float_operation::multiply, f("1E-30"), f("1E-30"))
                   .value()
                   .bits() == 0U &&
           combine(float_operation::add, f("-0.0"), f("-0.0")).value().bits() ==
               0x80000000U &&
           combine(float_operation::add, f("-0.0"), f("0.0")).value().bits() ==
               0U;
}
static_assert(arithmetic_traps_at_the_edges());

// A product and a sum are rounded separately. Fused, (1 + 2^-23)^2 - 1
// would keep the square's low bit, 2^-46.
constexpr auto products_are_not_fused() -> bool {
    auto const a = f("1.0000001");
    auto const square = combine(float_operation::multiply, a, a).value();
    auto const less = combine(float_operation::subtract, square, f("1.0"));
    return less.value() == f("2.3841858E-7");
}
static_assert(products_are_not_fused());

// Conversion widens exactly and narrows once, overflowing or underflowing
// as a literal would.
constexpr auto conversions_widen_and_narrow() -> bool {
    auto const narrowed = convert(f("1D300"), float_format::single);
    return convert(f("0.1"), float_format::double_).value() ==
               f("0.10000000149011612D0") &&
           convert(f("0.1D0"), float_format::single).value() == f("0.1") &&
           !narrowed.has_value() && narrowed.error() == float_trap::overflow &&
           convert(f("-1D-300"), float_format::single).value().bits() ==
               0x80000000U;
}
static_assert(conversions_widen_and_narrow());

// A float's spelling is the shortest decimal that reads back as it.
constexpr auto spellings_are_shortest() -> bool {
    auto const back = [](std::string_view spelling) {
        auto const x = f(spelling);
        return f(float_spelling(x)) == x;
    };
    return float_spelling(f("0.1")) == "1.0E-1" &&
           float_spelling(f("1.5D0")) == "1.5D0" &&
           float_spelling(f("1E10")) == "1.0E10" &&
           float_spelling(f("-0.0")) == "-0.0E0" &&
           float_spelling(f("0.0D0")) == "0.0D0" &&
           float_spelling(f("123.456")) == "1.23456E2" &&
           float_spelling(f("0.33333334")) == "3.3333334E-1" &&
           back("1.4E-45") && back("3.4028235E38") && back("0.1D0") &&
           back("-2.5937424601000023D0");
}
static_assert(spellings_are_shortest());

// The spellings at a double's extremes read back too. Their decimal digits
// divide integers of a thousand bits by powers of five, which a constant
// evaluation can do but not within the operation limit the build sets, so
// these are checked at run time only.
constexpr auto extreme_spellings_read_back() -> bool {
    auto const back = [](std::string_view spelling) {
        auto const x = f(spelling);
        return f(float_spelling(x)) == x;
    };
    return float_spelling(f("4.9D-324")) == "5.0D-324" &&
           back("1.7976931348623157D308") && back("2.2250738585072014D-308") &&
           back("-1.0D-300");
}

// RATIONALIZE is the simplest rational within half the last place.
constexpr auto rationalize_finds_the_simplest() -> bool {
    return rationalize(f("0.1")) == q("1/10") &&
           rationalize(f("0.5")) == q("1/2") &&
           rationalize(f("3.14")) == q("157/50") &&
           rationalize(f("0.1D0")) == q("1/10") &&
           rationalize(f("0.333")) == q("333/1000") &&
           rationalize(f("0.3333333")) == q("3195660/9586981") &&
           rationalize(f("1E-10")) == q("1/9999999520") &&
           rationalize(f("123.456")) == q("15432/125") &&
           rationalize(f("-0.75")) == q("-3/4") &&
           rationalize(f("1E10")) == q("10000000000") &&
           rationalize(f("-0.0")) == rational{};
}
static_assert(rationalize_finds_the_simplest());

// A float power is pow in double, rounded once to the format, and a result
// out of range is known before pow runs.
constexpr auto powers_are_checked_first() -> bool {
    auto const power = [](double base, double p, float_format format) {
        return float_power(base, p, format, base < 0).value();
    };
    auto const overflow =
        float_power(10.0, 400.0, float_format::double_, false);
    auto const single_overflow =
        float_power(2.0, 200.0, float_format::single, false);
    return power(2.0, 0.5, float_format::single) == f("1.4142135") &&
           power(1.5, 2.5, float_format::single) == f("2.755676") &&
           power(1.5, 2.5, float_format::double_) ==
               f("2.7556759606310752D0") &&
           power(1.1, 10.0, float_format::double_) ==
               f("2.5937424601000023D0") &&
           power(-8.0, 3.0, float_format::single) == f("-512.0") &&
           power(10.0, -45.0, float_format::single) == f("1.4012985E-45") &&
           power(10.0, -46.0, float_format::single).bits() == 0U &&
           power(2.0, 1000.0, float_format::double_) ==
               f("1.0715086071862673D301") &&
           power(2.0, -1074.0, float_format::double_).bits() == 1U &&
           power(10.0, -400.0, float_format::double_).bits() == 0U &&
           !overflow.has_value() && overflow.error() == float_trap::overflow &&
           !single_overflow.has_value();
}
static_assert(powers_are_checked_first());

TEST_CASE("FloatingTest - Literals") {
    CHECK(literals_round_to_nearest());
    CHECK(exact_values_round_trip());
    CHECK(rationals_round_ties_to_even());
}

TEST_CASE("FloatingTest - Arithmetic") {
    CHECK(arithmetic_traps_at_the_edges());
    CHECK(products_are_not_fused());
    CHECK(conversions_widen_and_narrow());
}

TEST_CASE("FloatingTest - Spellings") {
    CHECK(spellings_are_shortest());
    CHECK(extreme_spellings_read_back());
    CHECK(rationalize_finds_the_simplest());
}

TEST_CASE("FloatingTest - Powers") { CHECK(powers_are_checked_first()); }

} // namespace
