// src/smd/cl/eval/floating.hpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef SRC_SMD_CL_EVAL_FLOATING_HPP
#define SRC_SMD_CL_EVAL_FLOATING_HPP

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/rational.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/trampoline.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <compare>
#include <cstdint>
#include <expected>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace smd::cl::eval {

// 0bfa2bc7-142f-4677-a6bc-9062f9ace084
/// The two float formats `cl` has. SHORT-FLOAT is the same type as
/// SINGLE-FLOAT, and LONG-FLOAT as DOUBLE-FLOAT, as the CLHS entry for the
/// type SHORT-FLOAT allows.
enum class float_format : unsigned char {
    single, ///< IEEE 754 binary32.
    double_ ///< IEEE 754 binary64.
};

/// The sizes that describe a float format.
struct float_traits {
    int precision = 0;         ///< Significand bits, the hidden one included.
    int exponent_bits = 0;     ///< Bits in the biased exponent field.
    int least_exponent = 0;    ///< The power of two of the least subnormal.
    int overflow_exponent = 0; ///< The least power of two too large to hold.
};

/// Returns the sizes of @p format.
[[nodiscard]] constexpr auto traits_of(float_format format) -> float_traits {
    return format == float_format::single ? float_traits{24, 8, -149, 128}
                                          : float_traits{53, 11, -1074, 1024};
}

/// Returns the wider of two formats, the format of a result that combines
/// floats of both (CLHS 12.1.4.4).
[[nodiscard]] constexpr auto wider(float_format a, float_format b)
    -> float_format {
    return a == float_format::double_ || b == float_format::double_
               ? float_format::double_
               : float_format::single;
}

/// A float while it is being computed: its format and its value.
///
/// The value is a `double` for both formats; a single-float's is always a
/// value binary32 can hold, so converting it to `float` is exact. A float is
/// never an infinity or a NaN: every operation that would make one reports a
/// @ref float_trap instead, as SBCL's default traps do.
class floating {
  public:
    constexpr floating() = default;

    /// Returns the single-float @p f.
    [[nodiscard]] static constexpr auto of_single(float f) -> floating;

    /// Returns the double-float @p d.
    [[nodiscard]] static constexpr auto of_double(double d) -> floating;

    /// Returns the float of @p format whose IEEE 754 pattern is @p bits.
    [[nodiscard]] static constexpr auto of_bits(float_format format,
                                                std::uint64_t bits) -> floating;

    [[nodiscard]] constexpr auto format() const -> float_format {
        return format_;
    }

    [[nodiscard]] constexpr auto as_double() const -> double { return value_; }

    [[nodiscard]] constexpr auto as_single() const -> float {
        return static_cast<float>(value_);
    }

    /// Returns the IEEE 754 pattern in the low 32 or 64 bits.
    [[nodiscard]] constexpr auto bits() const -> std::uint64_t;

    /// Returns true if the sign bit is set, as it is for `-0.0`.
    [[nodiscard]] constexpr auto negative() const -> bool {
        return (std::bit_cast<std::uint64_t>(value_) >> 63) != 0;
    }

    [[nodiscard]] constexpr auto is_zero() const -> bool {
        return value_ == 0.0;
    }

    /// Returns this float with its sign changed, which is always exact.
    [[nodiscard]] constexpr auto operator-() const -> floating {
        return floating{format_, -value_};
    }

    // HIDDEN FRIEND
    /// Identity, as EQL compares floats: the same format and pattern.
    friend constexpr auto operator==(floating const &a, floating const &b)
        -> bool {
        return a.format_ == b.format_ && a.bits() == b.bits();
    }

  private:
    constexpr floating(float_format format, double value)
        : format_{format}, value_{value} {}

    float_format format_ = float_format::single; ///< The format.
    double value_ = 0.0; ///< The value, exactly a single-float if single.
};

/// Why a float operation has no float answer, each the condition SBCL's
/// default traps signal.
enum class float_trap : unsigned char {
    overflow,          ///< `floating-point-overflow`
    invalid_operation, ///< `floating-point-invalid-operation`
    division_by_zero,  ///< `division-by-zero`
    complex_result     ///< A complex number, which `cl` does not have.
};

/// A float, or why there is none.
using float_outcome = std::expected<floating, float_trap>;

/// A float as sign, integer significand and power of two: the value is
/// the significand times two to the exponent, negated if negative. This is
/// INTEGER-DECODE-FLOAT's reading.
struct float_parts {
    bool negative = false;         ///< The sign bit.
    std::uint64_t significand = 0; ///< The hidden bit included if normal.
    int exponent = 0;              ///< The power of two of the low bit.
};

/// Returns @p x as sign, significand and exponent.
[[nodiscard]] constexpr auto decompose(floating const &x) -> float_parts;

/// Returns the exact rational value of @p x; both zeros are zero.
[[nodiscard]] constexpr auto exact(floating const &x) -> rational;

/// Returns the float of @p format nearest @p r, ties to even, or
/// `overflow` if @p r is too large for it.
///
/// This is the one rounding every conversion to a float makes: from a
/// literal's decimal value, from a rational, and from a wider float. A
/// result too small for the least subnormal is a zero, negative if @p r is
/// negative or, when @p r is zero, if @p negative_zero says so.
[[nodiscard]] constexpr auto round_to_float(rational const &r,
                                            float_format format,
                                            bool negative_zero = false)
    -> float_outcome;

/// Returns @p x in @p format: exact when widening, rounded once when
/// narrowing.
[[nodiscard]] constexpr auto convert(floating const &x, float_format format)
    -> float_outcome;
// 0bfa2bc7-142f-4677-a6bc-9062f9ace084 end

// 06d3dbac-0290-449e-abc6-e9973f22a185
/// The four operations of IEEE 754 arithmetic that CLHS 12.1.4.1 puts
/// floats through.
enum class float_operation : unsigned char { add, subtract, multiply, divide };

/// Applies @p op to @p a and @p b, floats of one format, rounding the exact
/// result once, to nearest with ties to even.
///
/// When the operands' exponents show the result cannot overflow, C++'s own
/// arithmetic in the format computes it, which IEEE 754 rounds the same way
/// in a constant evaluation and at run time. Otherwise the result is
/// computed exactly with @ref rational and rounded by @ref round_to_float,
/// because a constant evaluation refuses an overflow rather than making an
/// infinity. A zero divisor is `division_by_zero`, or `invalid_operation`
/// if the dividend is zero too.
[[nodiscard]] constexpr auto combine(float_operation op, floating const &a,
                                     floating const &b) -> float_outcome;

/// Returns @p base to the power @p power, rounded to @p format, as SBCL's
/// EXPT computes a float power: C++'s `pow` in double, then rounded once.
///
/// The size of the result, the power times the binary logarithm of the
/// base, is estimated first, so a result that would overflow is
/// `overflow` and one below the least subnormal is a zero, before `pow`
/// could make an infinity or a zero that a constant evaluation refuses.
/// @pre @p base is not zero, and is positive unless @p power is an integer;
/// @p negative says whether the result is negative, an odd integer power
/// of a negative base.
[[nodiscard]] constexpr auto float_power(double base, double power,
                                         float_format format, bool negative)
    -> float_outcome;
// 06d3dbac-0290-449e-abc6-e9973f22a185 end

// c33128bb-b90a-4026-9025-816d9c1fbb1a
/// The functions of CLHS 12.2 that SBCL computes with the C library's
/// double functions, and `cl` with C++'s.
enum class float_function : unsigned char {
    sqrt,  ///< `std::sqrt`, for SQRT.
    exp,   ///< `std::exp`, for EXP.
    log,   ///< `std::log`, for LOG.
    log2,  ///< `std::log2`, for LOG of an integer, as SBCL's LOG2.
    log1p, ///< `std::log1p`, for LOG of a ratio near one.
    sin,   ///< `std::sin`, for SIN.
    cos,   ///< `std::cos`, for COS.
    tan,   ///< `std::tan`, for TAN.
    asin,  ///< `std::asin`, for ASIN.
    acos,  ///< `std::acos`, for ACOS.
    atan,  ///< `std::atan`, for ATAN of one argument.
    sinh,  ///< `std::sinh`, for SINH.
    cosh,  ///< `std::cosh`, for COSH.
    tanh   ///< `std::tanh`, for TANH.
};

/// Returns @p f of @p x, a double-float.
///
/// A constant evaluation folds a `<cmath>` call correctly rounded, and
/// refuses one whose result is an infinity, a NaN or a subnormal it would
/// have to round, so each function's domain and range are checked before
/// the call. A result that would be complex is `complex_result`, and LOG of
/// zero is `division_by_zero`, as SBCL signals it. An argument small enough
/// that the correctly rounded result is the argument itself, or one for
/// COS, is answered without a call, as the C library answers it. EXP, SINH
/// and COSH near a double's limits compute in long double, whose wider
/// exponent holds the result, and round its exact value once, to a
/// subnormal, a zero or `overflow`.
[[nodiscard]] constexpr auto elementary(float_function f, double x)
    -> float_outcome;

/// Returns the angle of the point (@p x, @p y), a double-float, as SBCL's
/// ATAN of two arguments computes it.
///
/// A zero @p x gives a multiple of pi/2 with the sign of @p y, or @p y
/// itself if both are zero and @p x is positive zero. A positive @p x far
/// larger than @p y gives the quotient @p y / @p x, which is the angle's
/// correctly rounded value and may be a subnormal or a zero that `atan2`
/// could not return in a constant evaluation; any other point is `atan2`.
[[nodiscard]] constexpr auto arc_tangent(double y, double x) -> float_outcome;

/// Returns @p x times two to @p count, as SBCL's SCALE-FLOAT computes it.
///
/// A result too large for the format is `overflow`. A result below the
/// least normal float keeps the bits of @p x's significand that the format
/// still holds and drops the rest, so it is truncated toward zero rather
/// than rounded, as SBCL shifts it.
[[nodiscard]] constexpr auto scale(floating const &x, long long count)
    -> float_outcome;
// c33128bb-b90a-4026-9025-816d9c1fbb1a end

// 1d7ad190-9549-4716-b266-8af1633af3a0
/// Returns the float a literal's spelling denotes, or `overflow` if it is
/// too large for its format.
///
/// The format is the exponent marker's: `D` and `L` double-float, and `E`,
/// `F`, `S` or none single-float, *read-default-float-format*'s initial
/// value. The value is the decimal spelling's exact rational, rounded once
/// by @ref round_to_float, so a literal is the float nearest its value.
/// @pre @p spelling is float syntax, as `reader::classify_number` decides.
[[nodiscard]] constexpr auto parse_float(std::string_view spelling)
    -> float_outcome;

/// The significant decimal digits of a nonzero float, and the power of
/// ten of the first: 0.15 is the digits "15" and the exponent -1.
struct decimal_digits {
    std::string digits{}; ///< At least one digit; the first is not zero.
    long long exponent{}; ///< The power of ten of the first digit.
};

/// Returns the fewest significant decimal digits that @ref parse_float
/// reads back as the magnitude of @p x, rounded to nearest at that many
/// places.
///
/// A subnormal gets the digits it would need if the format kept its full
/// precision below the least normal float, as SBCL prints it: 1.4012985e-45
/// rather than 1.0e-45 for the least single-float. They are more than the
/// fewest, and still read back.
/// @pre !x.is_zero()
[[nodiscard]] constexpr auto shortest_digits(floating const &x)
    -> decimal_digits;

/// Returns the shortest decimal spelling that @ref parse_float reads back
/// as @p x, with the marker `E` for a single-float and `D` for a double.
[[nodiscard]] constexpr auto float_spelling(floating const &x) -> std::string;

/// Returns RATIONALIZE of @p x: the simplest rational within half a unit
/// in the last place of @p x, by the continued fraction SBCL uses.
[[nodiscard]] constexpr auto rationalize(floating const &x) -> rational;
// 1d7ad190-9549-4716-b266-8af1633af3a0 end

namespace detail {

/// Returns true if @p v is a float of either format.
[[nodiscard]] constexpr auto is_float(value const &v) -> bool {
    return std::holds_alternative<value_single_float>(v) ||
           std::holds_alternative<value_double_float>(v);
}

/// Returns true if @p v is a rational or a float.
[[nodiscard]] constexpr auto is_real(value const &v) -> bool {
    return is_rational(v) || is_float(v);
}

/// Returns the float @p v holds, if it holds one.
[[nodiscard]] constexpr auto float_of(value const &v)
    -> std::optional<floating> {
    if (auto const *single = std::get_if<value_single_float>(&v)) {
        return floating::of_bits(float_format::single, single->bits);
    }
    if (auto const *wide = std::get_if<value_double_float>(&v)) {
        return floating::of_bits(float_format::double_,
                                 (std::uint64_t{wide->high} << 32) | wide->low);
    }
    return std::nullopt;
}

/// Returns @p x as a value.
[[nodiscard]] constexpr auto float_value(floating const &x) -> value {
    auto const bits = x.bits();
    if (x.format() == float_format::single) {
        return value{value_single_float{static_cast<std::uint32_t>(bits)}};
    }
    return value{value_double_float{static_cast<std::uint32_t>(bits),
                                    static_cast<std::uint32_t>(bits >> 32)}};
}

/// Returns a zero of @p format, negative if @p negative.
[[nodiscard]] constexpr auto signed_zero(float_format format, bool negative)
    -> floating {
    auto const t = traits_of(format);
    return floating::of_bits(
        format, std::uint64_t{negative} << (t.precision - 1 + t.exponent_bits));
}

/// Returns the float of @p format that is @p significand times two to
/// @p exponent, negated if @p negative.
/// @pre The significand has at most the format's precision in bits, and is
/// at least the hidden bit unless @p exponent is the least exponent.
[[nodiscard]] constexpr auto assemble(float_format format, bool negative,
                                      std::uint64_t significand,
                                      long long exponent) -> floating {
    auto const t = traits_of(format);
    int const fraction_bits = t.precision - 1;
    std::uint64_t const hidden = std::uint64_t{1} << fraction_bits;
    std::uint64_t const biased =
        significand >= hidden
            ? static_cast<std::uint64_t>(exponent - t.least_exponent + 1)
            : 0;
    return floating::of_bits(
        format, (std::uint64_t{negative} << (fraction_bits + t.exponent_bits)) |
                    (biased << fraction_bits) | (significand & (hidden - 1)));
}

/// Returns k with the magnitude of @p x below two to the k.
[[nodiscard]] constexpr auto upper_exponent(floating const &x) -> int {
    auto const biased = static_cast<int>(
        (std::bit_cast<std::uint64_t>(x.as_double()) >> 52) & 0x7ffU);
    return biased == 0 ? -1022 : biased - 1022;
}

/// Returns k with the magnitude of @p x at least two to the k.
/// @pre @p x is not zero.
[[nodiscard]] constexpr auto lower_exponent(floating const &x) -> int {
    auto const bits = std::bit_cast<std::uint64_t>(x.as_double());
    auto const biased = static_cast<int>((bits >> 52) & 0x7ffU);
    if (biased != 0) {
        return biased - 1023;
    }
    auto const fraction = bits & ((std::uint64_t{1} << 52) - 1);
    return static_cast<int>(std::bit_width(fraction)) - 1 - 1074;
}

/// C++'s own arithmetic on @p a and @p b in their format.
/// @pre The result is finite, and the divisor of a division is not zero.
[[nodiscard]] constexpr auto native(float_operation op, floating const &a,
                                    floating const &b) -> floating {
    auto const apply = [op](auto x, auto y) {
        switch (op) {
        case float_operation::add:
            return x + y;
        case float_operation::subtract:
            return x - y;
        case float_operation::multiply:
            return x * y;
        case float_operation::divide:
            break;
        }
        return x / y;
    };
    if (a.format() == float_format::single) {
        return floating::of_single(apply(a.as_single(), b.as_single()));
    }
    return floating::of_double(apply(a.as_double(), b.as_double()));
}

/// Returns the least integer not below @p r.
[[nodiscard]] constexpr auto ceiling_of(rational const &r) -> bignum {
    auto const [quotient, remainder] =
        truncate_divide(r.numerator(), r.denominator());
    return !remainder.is_zero() && !r.negative() ? quotient + bignum{1}
                                                 : quotient;
}

/// A positive rational as an integer ratio that need not be in lowest
/// terms: numerator over denominator.
///
/// The float functions compute with these rather than with @ref rational,
/// whose every operation reduces by a greatest common divisor, because the
/// powers of two and five a float or a decimal spelling brings are known
/// and need no reduction.
struct ratio {
    bignum numerator{};    ///< Not negative.
    bignum denominator{1}; ///< Positive, and odd for a float or a spelling.
    long long twos = 0;    ///< The value is also times two to this power.
};

/// Returns @p n times two to @p twos times five to @p fives, a power of ten
/// when the two are equal, as a ratio.
/// @pre @p n is not negative.
[[nodiscard]] constexpr auto scaled(bignum n, long long twos, long long fives)
    -> ratio {
    auto const five_power = [](long long k) {
        return power(bignum{5}, static_cast<unsigned long long>(k));
    };
    bignum numerator = fives > 0 ? n * five_power(fives) : std::move(n);
    bignum denominator = fives < 0 ? five_power(-fives) : bignum{1};
    return ratio{std::move(numerator), std::move(denominator), twos};
}

/// The truncated quotient of a division, what it left, and the divisor.
struct division {
    bignum quotient{};  ///< Truncated toward zero.
    bignum remainder{}; ///< Less than the divisor.
    bignum divisor{};   ///< What the remainder is compared with.
};

/// Divides @p r's numerator times two to @p twos by its denominator.
///
/// A denominator of one makes the division a shift, so a float's exact value,
/// whose denominator is always a power of two, never reaches the bignum
/// division, which takes one step for each bit of the dividend.
[[nodiscard]] constexpr auto divide(ratio const &r, long long twos)
    -> division {
    if (twos >= 0) {
        auto [quotient, remainder] =
            truncate_divide(arithmetic_shift(r.numerator, twos), r.denominator);
        return division{std::move(quotient), std::move(remainder),
                        r.denominator};
    }
    if (r.denominator == bignum{1}) {
        auto quotient = arithmetic_shift(r.numerator, twos);
        auto remainder = r.numerator - arithmetic_shift(quotient, -twos);
        return division{std::move(quotient), std::move(remainder),
                        arithmetic_shift(bignum{1}, -twos)};
    }
    bignum divisor = arithmetic_shift(r.denominator, -twos);
    auto [quotient, remainder] = truncate_divide(r.numerator, divisor);
    return division{std::move(quotient), std::move(remainder),
                    std::move(divisor)};
}

/// Returns true if twice @p at's remainder passes its divisor, or equals it
/// with an odd quotient: whether rounding to nearest, ties to even, rounds
/// the quotient up.
[[nodiscard]] constexpr auto rounds_up(division const &at) -> bool {
    auto const order = arithmetic_shift(at.remainder, 1) <=> at.divisor;
    return order == std::strong_ordering::greater ||
           (order == std::strong_ordering::equal && at.quotient.is_odd());
}

/// Compares two ratios by cross-multiplying, with the powers of two
/// aligned.
[[nodiscard]] constexpr auto compare(ratio const &a, ratio const &b)
    -> std::strong_ordering {
    long long const low = std::min(a.twos, b.twos);
    return arithmetic_shift(a.numerator * b.denominator, a.twos - low) <=>
           arithmetic_shift(b.numerator * a.denominator, b.twos - low);
}

/// Returns @p r rounded to the nearest float of @p format, ties to even,
/// negated if @p negative, or `overflow`.
[[nodiscard]] constexpr auto round_ratio(ratio const &r, bool negative,
                                         float_format format) -> float_outcome;

/// Returns the exact value of @p x's magnitude as a ratio.
[[nodiscard]] constexpr auto magnitude_ratio(floating const &x) -> ratio {
    auto const parts = decompose(x);
    return scaled(bignum{static_cast<long long>(parts.significand)},
                  parts.exponent, 0);
}

/// The state of RATIONALIZE's continued fraction: the interval still to
/// search, the last two convergents, and at the end the answer.
struct continued_fraction {
    rational low{};    ///< The interval's lower end.
    rational high{};   ///< The interval's upper end.
    bignum p0{};       ///< The convergent before last, numerator.
    bignum q0{1};      ///< The convergent before last, denominator.
    bignum p1{1};      ///< The last convergent, numerator.
    bignum q1{};       ///< The last convergent, denominator.
    rational answer{}; ///< The simplest rational, once found.
};

/// Returns a positive long double's exact value. The format's significand
/// has 64 bits, so its value is an integer of 64 bits times a power of two.
/// @pre @p v is positive and finite.
[[nodiscard]] constexpr auto exact_long(long double v) -> ratio {
    auto exponent = static_cast<long long>(std::floor(std::log2(v)));
    long double fraction = std::ldexp(v, static_cast<int>(-exponent));
    if (fraction >= 2.0L) {
        fraction /= 2.0L;
        ++exponent;
    }
    if (fraction < 1.0L) {
        fraction *= 2.0L;
        --exponent;
    }
    auto const significand =
        static_cast<std::uint64_t>(std::ldexp(fraction, 63));
    std::array const digits{static_cast<bignum_digit>(significand),
                            static_cast<bignum_digit>(significand >> 32)};
    return scaled(bignum::from_digits(false, digits), exponent - 63, 0);
}

} // namespace detail

constexpr auto floating::of_single(float f) -> floating {
    return floating{float_format::single, static_cast<double>(f)};
}

constexpr auto floating::of_double(double d) -> floating {
    return floating{float_format::double_, d};
}

constexpr auto floating::of_bits(float_format format, std::uint64_t bits)
    -> floating {
    if (format == float_format::single) {
        return of_single(
            std::bit_cast<float>(static_cast<std::uint32_t>(bits)));
    }
    return of_double(std::bit_cast<double>(bits));
}

constexpr auto floating::bits() const -> std::uint64_t {
    if (format_ == float_format::single) {
        return std::bit_cast<std::uint32_t>(as_single());
    }
    return std::bit_cast<std::uint64_t>(value_);
}

constexpr auto decompose(floating const &x) -> float_parts {
    auto const t = traits_of(x.format());
    int const fraction_bits = t.precision - 1;
    auto const bits = x.bits();
    auto const biased = static_cast<int>(
        (bits >> fraction_bits) & ((std::uint64_t{1} << t.exponent_bits) - 1));
    auto const fraction = bits & ((std::uint64_t{1} << fraction_bits) - 1);
    bool const negative =
        ((bits >> (fraction_bits + t.exponent_bits)) & 1U) != 0;
    if (biased == 0) {
        return float_parts{negative, fraction, t.least_exponent};
    }
    return float_parts{negative, fraction | (std::uint64_t{1} << fraction_bits),
                       biased - 1 + t.least_exponent};
}

constexpr auto exact(floating const &x) -> rational {
    auto const parts = decompose(x);
    if (parts.significand == 0) {
        return rational{};
    }
    // With its trailing zeros moved into the exponent, the significand is
    // odd, so it has no common divisor with a power of two.
    auto const zeros = std::countr_zero(parts.significand);
    bignum const size{static_cast<long long>(parts.significand >> zeros)};
    bignum const n = parts.negative ? -size : size;
    long long const exponent = parts.exponent + zeros;
    if (exponent >= 0) {
        return rational{arithmetic_shift(n, exponent)};
    }
    return rational::in_lowest_terms(n, arithmetic_shift(bignum{1}, -exponent));
}

constexpr auto round_to_float(rational const &r, float_format format,
                              bool negative_zero) -> float_outcome {
    if (r.is_zero()) {
        return detail::signed_zero(format, negative_zero);
    }
    bool const negative = r.negative();
    // The denominator's factors of two go into the power of two, so a
    // rational whose denominator is one is rounded by shifting alone.
    auto const &digits = r.denominator().magnitude();
    auto const zero_digits = std::ranges::distance(
        digits | std::views::take_while([](bignum_digit d) { return d == 0; }));
    long long const zeros =
        zero_digits * bignum_digit_bits +
        std::countr_zero(digits[static_cast<std::size_t>(zero_digits)]);
    return detail::round_ratio(
        detail::ratio{negative ? -r.numerator() : r.numerator(),
                      arithmetic_shift(r.denominator(), -zeros), -zeros},
        negative, format);
}

namespace detail {

constexpr auto round_ratio(ratio const &r, bool negative, float_format format)
    -> float_outcome {
    if (r.numerator.is_zero()) {
        return signed_zero(format, negative);
    }
    auto const t = traits_of(format);
    // The value lies in [2^(span - 1), 2^(span + 1)).
    long long const span =
        integer_length(r.numerator) - integer_length(r.denominator) + r.twos;
    if (span - 1 >= t.overflow_exponent) {
        return std::unexpected{float_trap::overflow};
    }
    if (span + 1 < t.least_exponent) {
        return signed_zero(format, negative);
    }
    // The significand's low bit is two to the shift. The quotient at the
    // first guess has the precision in bits or one more; one more means the
    // guess was one too low.
    long long shift = std::max<long long>(span - t.precision, t.least_exponent);
    auto at = divide(r, r.twos - shift);
    if (integer_length(at.quotient) > t.precision) {
        ++shift;
        at = divide(r, r.twos - shift);
    }
    bignum significand = rounds_up(at) ? at.quotient + bignum{1} : at.quotient;
    if (integer_length(significand) > t.precision) {
        // Rounding up carried into a new bit: the significand is a power
        // of two, and halving it is exact.
        significand = arithmetic_shift(significand, -1);
        ++shift;
    }
    if (significand.is_zero()) {
        return signed_zero(format, negative);
    }
    if (shift + integer_length(significand) > t.overflow_exponent) {
        return std::unexpected{float_trap::overflow};
    }
    return assemble(format, negative, *small_magnitude(significand), shift);
}

} // namespace detail

constexpr auto convert(floating const &x, float_format format)
    -> float_outcome {
    if (x.format() == format) {
        return x;
    }
    if (format == float_format::double_) {
        return floating::of_double(x.as_double());
    }
    return detail::round_ratio(detail::magnitude_ratio(x), x.negative(),
                               format);
}

constexpr auto combine(float_operation op, floating const &a, floating const &b)
    -> float_outcome {
    if (op == float_operation::divide && b.is_zero()) {
        return std::unexpected{a.is_zero() ? float_trap::invalid_operation
                                           : float_trap::division_by_zero};
    }
    auto const t = traits_of(a.format());
    // A result below two to this power cannot round to an infinity.
    int const limit = t.overflow_exponent - 1;
    int const ka = detail::upper_exponent(a);
    int const kb = detail::upper_exponent(b);
    bool const safe = [&] {
        switch (op) {
        case float_operation::multiply:
            return ka + kb <= limit;
        case float_operation::divide:
            return ka - detail::lower_exponent(b) <= limit;
        case float_operation::add:
        case float_operation::subtract:
            break;
        }
        return std::max(ka, kb) + 1 <= limit;
    }();
    if (safe) {
        return detail::native(op, a, b);
    }
    // Exactly, each operand is a signed significand times a power of two,
    // so the result is an integer ratio times a power of two.
    auto const pa = decompose(a);
    auto const pb = decompose(b);
    auto const signed_of = [](float_parts const &p) {
        bignum const size{static_cast<long long>(p.significand)};
        return p.negative ? -size : size;
    };
    bignum const ma = signed_of(pa);
    bignum const mb = signed_of(pb);
    auto const rounded = [&a](bignum const &n, bignum const &d,
                              long long twos) {
        bool const negative = n.negative();
        return detail::round_ratio(detail::ratio{negative ? -n : n, d, twos},
                                   negative, a.format());
    };
    switch (op) {
    case float_operation::multiply:
        return rounded(ma * mb, bignum{1}, pa.exponent + pb.exponent);
    case float_operation::divide:
        return rounded(mb.negative() ? -ma : ma, mb.negative() ? -mb : mb,
                       pa.exponent - pb.exponent);
    case float_operation::add:
    case float_operation::subtract:
        break;
    }
    // Aligned at the lower exponent, the sum is an integer. Only a sum or a
    // difference of operands this large can be zero, and an exact zero sum
    // rounds to positive zero.
    int const low = std::min(pa.exponent, pb.exponent);
    bignum const xa = arithmetic_shift(ma, pa.exponent - low);
    bignum const xb = arithmetic_shift(mb, pb.exponent - low);
    return rounded(op == float_operation::add ? xa + xb : xa - xb, bignum{1},
                   low);
}

constexpr auto float_power(double base, double power, float_format format,
                           bool negative) -> float_outcome {
    auto const t = traits_of(format);
    long double const magnitude = base < 0 ? -static_cast<long double>(base)
                                           : static_cast<long double>(base);
    // The result's binary logarithm, in long double, whose range holds the
    // product of any double power and any double's logarithm.
    long double const size =
        static_cast<long double>(power) * std::log2(magnitude);
    if (size > static_cast<long double>(t.overflow_exponent) + 1.0L) {
        return std::unexpected{float_trap::overflow};
    }
    if (size < static_cast<long double>(t.least_exponent) - 2.0L) {
        return detail::signed_zero(format, negative);
    }
    if (size > -1000.0L && size < 1000.0L) {
        // Well inside a double's range: neither an infinity nor a zero.
        auto const result = floating::of_double(std::pow(base, power));
        return convert(result, format);
    }
    // Near a double's limits, long double's wider exponent holds the power,
    // and its exact value is rounded once.
    auto const wide = std::pow(static_cast<long double>(base),
                               static_cast<long double>(power));
    return detail::round_ratio(detail::exact_long(wide < 0 ? -wide : wide),
                               negative, format);
}

// 0c98fb76-dc55-4aed-8d43-81e6a55d0c27
namespace detail {

/// Returns a long double result rounded once to a double, negated if
/// @p negative: a subnormal, a zero, or `overflow`.
/// @pre @p wide is finite and not negative.
[[nodiscard]] constexpr auto round_long(long double wide, bool negative)
    -> float_outcome {
    if (wide == 0.0L) {
        return signed_zero(float_format::double_, negative);
    }
    return round_ratio(exact_long(wide), negative, float_format::double_);
}

/// The argument below which a function whose series starts with its
/// argument, such as SIN, rounds to the argument: the next term is under a
/// quarter of a unit in the last place.
inline constexpr double near_zero = 0x1p-30;

/// The magnitude beyond which EXP, SINH and COSH are computed in long
/// double, and the one beyond which their result is outside every double.
inline constexpr double near_limit = 708.0;
inline constexpr double beyond_limit = 1000.0;

} // namespace detail

constexpr auto elementary(float_function f, double x) -> float_outcome {
    auto const done = [](double r) -> float_outcome {
        return floating::of_double(r);
    };
    double const magnitude = x < 0 ? -x : x;
    bool const near_zero = magnitude < detail::near_zero;
    bool const negative = std::signbit(x);
    switch (f) {
    case float_function::sqrt:
        if (x < 0) {
            return std::unexpected{float_trap::complex_result};
        }
        return done(std::sqrt(x));
    case float_function::exp:
        if (x > detail::beyond_limit) {
            return std::unexpected{float_trap::overflow};
        }
        if (x < -detail::beyond_limit) {
            return detail::signed_zero(float_format::double_, false);
        }
        if (magnitude > detail::near_limit) {
            return detail::round_long(std::exp(static_cast<long double>(x)),
                                      false);
        }
        return done(std::exp(x));
    case float_function::log:
    case float_function::log2:
        if (x == 0) {
            return std::unexpected{float_trap::division_by_zero};
        }
        if (x < 0) {
            return std::unexpected{float_trap::complex_result};
        }
        return done(f == float_function::log ? std::log(x) : std::log2(x));
    case float_function::log1p:
        // log1p(x) is x less x squared over two, so it rounds to x only
        // when that is under half a unit in the last place.
        if (magnitude < 0x1p-60) {
            return done(x);
        }
        return done(std::log1p(x));
    case float_function::sin:
        return done(near_zero ? x : std::sin(x));
    case float_function::tan:
        return done(near_zero ? x : std::tan(x));
    case float_function::atan:
        return done(near_zero ? x : std::atan(x));
    case float_function::tanh:
        return done(near_zero ? x : std::tanh(x));
    case float_function::cos:
        return done(near_zero ? 1.0 : std::cos(x));
    case float_function::asin:
    case float_function::acos:
        if (magnitude > 1.0) {
            return std::unexpected{float_trap::complex_result};
        }
        if (f == float_function::asin && near_zero) {
            return done(x);
        }
        return done(f == float_function::asin ? std::asin(x) : std::acos(x));
    case float_function::sinh:
    case float_function::cosh:
        if (f == float_function::sinh && near_zero) {
            return done(x);
        }
        if (f == float_function::cosh && near_zero) {
            return done(1.0);
        }
        if (magnitude > detail::beyond_limit) {
            return std::unexpected{float_trap::overflow};
        }
        if (magnitude > detail::near_limit) {
            auto const wide = static_cast<long double>(magnitude);
            return f == float_function::sinh
                       ? detail::round_long(std::sinh(wide), negative)
                       : detail::round_long(std::cosh(wide), false);
        }
        return done(f == float_function::sinh ? std::sinh(x) : std::cosh(x));
    }
    std::unreachable();
}

constexpr auto arc_tangent(double y, double x) -> float_outcome {
    auto const done = [](double r) -> float_outcome {
        return floating::of_double(r);
    };
    if (x == 0) {
        if (y == 0) {
            return done(std::signbit(x) ? std::copysign(std::numbers::pi, y)
                                        : y);
        }
        return done(std::copysign(std::numbers::pi / 2, y));
    }
    if (x > 0 && (y == 0 || std::ilogb(y) - std::ilogb(x) < -60)) {
        // The angle is y / x less a term below a unit in the last place
        // of the quotient's square.
        return combine(float_operation::divide, floating::of_double(y),
                       floating::of_double(x));
    }
    return done(std::atan2(y, x));
}

constexpr auto scale(floating const &x, long long count) -> float_outcome {
    if (x.is_zero()) {
        return x;
    }
    auto const t = traits_of(x.format());
    auto const parts = decompose(x);
    long long const top = parts.exponent + std::bit_width(parts.significand);
    if (count > t.overflow_exponent - top) {
        return std::unexpected{float_trap::overflow};
    }
    if (count < t.least_exponent - top) {
        return detail::signed_zero(x.format(), parts.negative);
    }
    long long const exponent = parts.exponent + count;
    if (exponent >= t.least_exponent) {
        return detail::round_ratio(
            detail::scaled(bignum{static_cast<long long>(parts.significand)},
                           exponent, 0),
            parts.negative, x.format());
    }
    // The bits below the least subnormal are shifted out.
    auto const kept = parts.significand >> (t.least_exponent - exponent);
    if (kept == 0) {
        return detail::signed_zero(x.format(), parts.negative);
    }
    return detail::assemble(x.format(), parts.negative, kept, t.least_exponent);
}
// 0c98fb76-dc55-4aed-8d43-81e6a55d0c27 end

constexpr auto parse_float(std::string_view spelling) -> float_outcome {
    bool const negative = spelling.starts_with('-');
    if (negative || spelling.starts_with('+')) {
        spelling.remove_prefix(1);
    }
    auto const is_marker = [](char c) {
        return std::string_view{"ESFDLesfdl"}.contains(c);
    };
    auto const marker = std::ranges::find_if(spelling, is_marker);
    bool const has_marker = marker != spelling.end();
    auto const position = static_cast<std::size_t>(
        std::ranges::distance(spelling.begin(), marker));
    float_format const format =
        has_marker && std::string_view{"DLdl"}.contains(*marker)
            ? float_format::double_
            : float_format::single;
    std::string_view const mantissa = spelling.substr(0, position);
    std::string_view exponent_text =
        has_marker ? spelling.substr(position + 1) : std::string_view{};
    bool const exponent_negative = exponent_text.starts_with('-');
    if (exponent_negative || exponent_text.starts_with('+')) {
        exponent_text.remove_prefix(1);
    }
    // An exponent past a million says only that the value is out of range,
    // so the accumulation stops there rather than overflowing.
    long long const exponent_size = std::ranges::fold_left(
        exponent_text, 0LL, [](long long so_far, char c) {
            return std::min(so_far * 10 + (c - '0'), 1'000'000LL);
        });
    long long const exponent =
        exponent_negative ? -exponent_size : exponent_size;
    auto const dot = mantissa.find('.');
    long long const fraction_digits =
        dot == std::string_view::npos
            ? 0
            : static_cast<long long>(mantissa.size() - dot - 1);
    auto const digits = mantissa |
                        std::views::filter([](char c) { return c != '.'; }) |
                        std::ranges::to<std::string>();
    auto const m = bignum::parse(digits, 10);
    if (!m || m->is_zero()) {
        return detail::signed_zero(format, negative);
    }
    // The value is m times ten to the scale, and m is at least one and has
    // at most as many digits as were spelled.
    long long const scale = exponent - fraction_digits;
    if (scale > 400) {
        return std::unexpected{float_trap::overflow};
    }
    if (scale + std::ssize(digits) < -400) {
        return detail::signed_zero(format, negative);
    }
    // Clinger's fast path: a significand the format holds exactly, times or
    // divided by a power of ten it holds exactly, is one operation of the
    // format's arithmetic, rounded once.
    auto const t = traits_of(format);
    auto const small = detail::small_magnitude(*m);
    long long const exact_powers = format == float_format::single ? 10 : 22;
    if (small && *small <= (std::uint64_t{1} << t.precision) &&
        scale >= -exact_powers && scale <= exact_powers) {
        auto const ten_to = [](long long k) {
            return std::ranges::fold_left(
                std::views::iota(0LL, k), 1.0,
                [](double so_far, long long) { return so_far * 10.0; });
        };
        double const unit = ten_to(scale < 0 ? -scale : scale);
        auto const fast = [&](auto significand, auto ten) {
            auto const value =
                scale < 0 ? significand / ten : significand * ten;
            return negative ? -value : value;
        };
        if (format == float_format::single) {
            return floating::of_single(
                fast(static_cast<float>(*small), static_cast<float>(unit)));
        }
        return floating::of_double(fast(static_cast<double>(*small), unit));
    }
    return detail::round_ratio(detail::scaled(*m, scale, scale), negative,
                               format);
}

constexpr auto shortest_digits(floating const &x) -> decimal_digits {
    auto const r = detail::magnitude_ratio(x);
    auto const target = x.negative() ? -x : x;
    // r lies in [2^(span - 1), 2^(span + 1)), so its decade, the e with
    // 10^e <= r < 10^(e + 1), is at least the floor of (span - 1) log10 2
    // and at most one more.
    long long const span =
        integer_length(r.numerator) - integer_length(r.denominator) + r.twos;
    long long const product = (span - 1) * 30103;
    long long const estimate =
        product >= 0 ? product / 100000 : -((-product + 99999) / 100000);
    auto const decades = std::views::iota(estimate, estimate + 2);
    long long const decade = *std::ranges::find_if(decades, [&r](long long e) {
        return detail::compare(detail::scaled(bignum{1}, e + 1, e + 1), r) ==
               std::strong_ordering::greater;
    });
    // The digits of r to so many significant places, and the power of ten
    // of the last one.
    auto const digits_to = [&x, decade](long long places) {
        long long const unit = decade - places + 1;
        auto const parts = decompose(x);
        auto const in_units =
            detail::scaled(bignum{static_cast<long long>(parts.significand)},
                           parts.exponent - unit, -unit);
        auto const at = detail::divide(in_units, in_units.twos);
        return std::pair{detail::rounds_up(at) ? at.quotient + bignum{1}
                                               : at.quotient,
                         unit};
    };
    // A subnormal is spelled as SBCL spells it, with the digits that would
    // read back if the format kept its full precision below the least
    // normal float: both sides are scaled up by the precision, where every
    // float is normal, and compared there.
    auto const t = traits_of(x.format());
    bool const subnormal =
        decompose(x).significand < (std::uint64_t{1} << (t.precision - 1));
    long long const lift = subnormal ? t.precision : 0;
    auto const lifted = scale(target, lift).value();
    auto const reads_back = [&](long long places) {
        auto const [digits, unit] = digits_to(places);
        auto const back = detail::round_ratio(
            detail::scaled(digits, unit + lift, unit), false, x.format());
        return back.has_value() && *back == lifted;
    };
    // Rounding to more places is rounding to a finer grid that contains
    // the coarser one, so it is never further from the value: once some
    // number of places reads back, every larger number does. The fewest is
    // found by doubling the places until they read back, seventeen always
    // do, and then bisecting below, so a short spelling takes few tries and
    // a long one no more than six.
    constexpr std::array bounds{0LL, 1LL, 2LL, 4LL, 8LL, 17LL};
    auto const upper =
        std::ranges::find_if(bounds | std::views::drop(1), reads_back);
    auto const between =
        std::views::iota(*std::ranges::prev(upper) + 1, *upper);
    auto const first = std::ranges::partition_point(
        between, [&reads_back](long long n) { return !reads_back(n); });
    long long const places =
        first == std::ranges::end(between) ? *upper : *first;
    auto const [digits, unit] = digits_to(places);
    auto text = digits.decimal();
    long long const exponent = unit + std::ssize(text) - 1;
    // Rounding up can carry into a new place, as 9.96 to two places is
    // 10.0; the zeros it leaves are not significant.
    text.erase(text.find_last_not_of('0') + 1);
    return decimal_digits{std::move(text), exponent};
}

constexpr auto float_spelling(floating const &x) -> std::string {
    std::string const marker = x.format() == float_format::single ? "E" : "D";
    std::string const sign = x.negative() ? "-" : "";
    if (x.is_zero()) {
        return sign + "0.0" + marker + "0";
    }
    auto const [text, shown] = shortest_digits(x);
    std::string const rest = text.size() > 1 ? text.substr(1) : "0";
    return sign + text.substr(0, 1) + "." + rest + marker +
           bignum{shown}.decimal();
}

constexpr auto rationalize(floating const &x) -> rational {
    auto const parts = decompose(x);
    bignum const significand{static_cast<long long>(parts.significand)};
    if (significand.is_zero() || parts.exponent >= 0) {
        auto const n =
            arithmetic_shift(significand, std::max(parts.exponent, 0));
        return rational{parts.negative ? -n : n};
    }
    // x is within half its last place of every rational in the open interval
    // ((2m - 1) / 2^(1 - e), (2m + 1) / 2^(1 - e)).
    auto const twice = arithmetic_shift(significand, 1);
    auto const below = arithmetic_shift(bignum{1}, 1 - parts.exponent);
    detail::continued_fraction state{};
    state.low = rational::quotient(twice - bignum{1}, below);
    state.high = rational::quotient(twice + bignum{1}, below);
    (void)foundation::trampoline(
        state, std::numeric_limits<int>::max(),
        [](detail::continued_fraction &at) {
            auto const c = detail::ceiling_of(at.low);
            if (rational{c} < at.high) {
                at.answer =
                    rational::quotient(c * at.p1 + at.p0, c * at.q1 + at.q0);
                return foundation::step_status::done;
            }
            auto const k = c - bignum{1};
            auto p2 = k * at.p1 + at.p0;
            auto q2 = k * at.q1 + at.q0;
            rational const one{bignum{1}};
            auto low = one / (at.high - rational{k});
            auto high = one / (at.low - rational{k});
            at.low = std::move(low);
            at.high = std::move(high);
            at.p0 = std::exchange(at.p1, std::move(p2));
            at.q0 = std::exchange(at.q1, std::move(q2));
            return foundation::step_status::running;
        });
    return parts.negative ? -state.answer : state.answer;
}

} // namespace smd::cl::eval

#endif
