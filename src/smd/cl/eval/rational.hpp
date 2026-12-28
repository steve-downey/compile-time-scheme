// src/smd/cl/eval/rational.hpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef SRC_SMD_CL_EVAL_RATIONAL_HPP
#define SRC_SMD_CL_EVAL_RATIONAL_HPP

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/trampoline.hpp>

#include <array>
#include <compare>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>

namespace smd::cl::eval {

/// Returns the greatest common divisor of @p a and @p b, which is never
/// negative; that of zero and zero is zero.
///
/// It is Euclid's algorithm, one remainder per step. Each remainder is at
/// most half the dividend two steps before, so there are at most about
/// twice as many steps as bits, and a step whose operands fit in 64 bits
/// finishes the computation in machine arithmetic. Integers that are
/// fixnums, or the products of two, never reach the bignum division.
[[nodiscard]] constexpr auto gcd(bignum const &a, bignum const &b) -> bignum;

// 533f28cf-8855-4d64-b5ff-25ed669800cc
/// A rational number while it is being computed: an integer numerator and a
/// positive integer denominator with no common divisor but one.
///
/// So every rational has one representation, and equality and order are
/// those of the value. A rational whose denominator is one is an integer;
/// see @ref detail::rational_value for how one becomes a value.
class rational {
  public:
    /// Zero.
    constexpr rational() = default;

    /// The integer @p integer.
    constexpr explicit rational(bignum integer)
        : numerator_{std::move(integer)} {}

    /// The quotient @p numerator / @p denominator, in lowest terms.
    /// @pre !denominator.is_zero()
    [[nodiscard]] static constexpr auto quotient(bignum const &numerator,
                                                 bignum const &denominator)
        -> rational;

    /// The rational @p numerator / @p denominator, which are already in
    /// lowest terms, as a ratio in a heap keeps them.
    /// @pre denominator is positive, and gcd(numerator, denominator) is one
    [[nodiscard]] static constexpr auto in_lowest_terms(bignum numerator,
                                                        bignum denominator)
        -> rational {
        return rational{std::move(numerator), std::move(denominator)};
    }

    /// The rational that @p spelling denotes in @p radix: an integer, or a
    /// ratio, an integer then `/` then unsigned digits, as the reader
    /// accepts. Nothing if it is neither, or if its denominator is zero.
    [[nodiscard]] static constexpr auto parse(std::string_view spelling,
                                              int radix)
        -> std::optional<rational>;

    /// Returns the numerator, which carries the sign.
    [[nodiscard]] constexpr auto numerator() const -> bignum const & {
        return numerator_;
    }

    /// Returns the denominator, which is positive.
    [[nodiscard]] constexpr auto denominator() const -> bignum const & {
        return denominator_;
    }

    /// Returns true if the denominator is one.
    [[nodiscard]] constexpr auto is_integer() const -> bool {
        return denominator_ == bignum{1};
    }

    /// Returns true if this rational is zero.
    [[nodiscard]] constexpr auto is_zero() const -> bool {
        return numerator_.is_zero();
    }

    /// Returns true if this rational is less than zero.
    [[nodiscard]] constexpr auto negative() const -> bool {
        return numerator_.negative();
    }

    /// Returns the rational with this one's size and the other sign.
    [[nodiscard]] constexpr auto operator-() const -> rational {
        return rational{-numerator_, denominator_};
    }

    // HIDDEN FRIEND
    friend constexpr auto operator==(rational const &, rational const &)
        -> bool = default;

    // HIDDEN FRIEND
    // The denominators are positive, so cross-multiplying keeps the order.
    friend constexpr auto operator<=>(rational const &a, rational const &b)
        -> std::strong_ordering {
        return a.numerator_ * b.denominator_ <=> b.numerator_ * a.denominator_;
    }

    // HIDDEN FRIEND
    friend constexpr auto operator+(rational const &a, rational const &b)
        -> rational {
        return quotient(a.numerator_ * b.denominator_ +
                            b.numerator_ * a.denominator_,
                        a.denominator_ * b.denominator_);
    }

    // HIDDEN FRIEND
    friend constexpr auto operator-(rational const &a, rational const &b)
        -> rational {
        return a + -b;
    }

    // HIDDEN FRIEND
    friend constexpr auto operator*(rational const &a, rational const &b)
        -> rational {
        return quotient(a.numerator_ * b.numerator_,
                        a.denominator_ * b.denominator_);
    }

    // HIDDEN FRIEND
    /// @pre !b.is_zero()
    friend constexpr auto operator/(rational const &a, rational const &b)
        -> rational {
        return quotient(a.numerator_ * b.denominator_,
                        a.denominator_ * b.numerator_);
    }

  private:
    /// The rational with these parts, which are already in lowest terms
    /// with a positive denominator.
    constexpr rational(bignum numerator, bignum denominator)
        : numerator_{std::move(numerator)},
          denominator_{std::move(denominator)} {}

    bignum numerator_{};    ///< Carries the sign.
    bignum denominator_{1}; ///< Positive.
};
// 533f28cf-8855-4d64-b5ff-25ed669800cc end

/// Returns @p base to the integer power @p exponent: each part of the base
/// to the size of the power, and the reciprocal of that if the power is
/// negative. Powers of parts with no common divisor have none, so the
/// result is already in lowest terms.
/// @pre !base.is_zero() || exponent >= 0
[[nodiscard]] constexpr auto power(rational const &base, long long exponent)
    -> rational;

namespace detail {

/// Returns the magnitude of @p n as a 64-bit integer, if it fits.
[[nodiscard]] constexpr auto small_magnitude(bignum const &n)
    -> std::optional<std::uint64_t> {
    auto const digits = n.magnitude();
    if (digits.size() > 2) {
        return std::nullopt;
    }
    return std::ranges::fold_right(digits, std::uint64_t{0},
                                   [](bignum_digit d, std::uint64_t higher) {
                                       return (higher << bignum_digit_bits) | d;
                                   });
}

/// The state of Euclid's algorithm: the pair whose divisor is the answer
/// once the other is zero.
struct euclid {
    bignum a{}; ///< The dividend, and at the end the divisor.
    bignum b{}; ///< The divisor.
};

} // namespace detail

constexpr auto gcd(bignum const &a, bignum const &b) -> bignum {
    auto const size = [](bignum const &n) { return n.negative() ? -n : n; };
    detail::euclid state{size(a), size(b)};
    (void)foundation::trampoline(
        state, std::numeric_limits<int>::max(), [](detail::euclid &at) {
            auto const small_a = detail::small_magnitude(at.a);
            auto const small_b = detail::small_magnitude(at.b);
            if (small_a && small_b) {
                auto const g = std::gcd(*small_a, *small_b);
                std::array const digits{
                    static_cast<bignum_digit>(g),
                    static_cast<bignum_digit>(g >> bignum_digit_bits)};
                at.a = bignum::from_digits(false, digits);
                at.b = bignum{};
                return foundation::step_status::done;
            }
            if (at.b.is_zero()) {
                return foundation::step_status::done;
            }
            auto remainder = truncate_divide(at.a, at.b).second;
            at.a = std::exchange(at.b, std::move(remainder));
            return foundation::step_status::running;
        });
    return std::move(state.a);
}

constexpr auto rational::quotient(bignum const &numerator,
                                  bignum const &denominator) -> rational {
    auto const common = gcd(numerator, denominator);
    bool const flip = denominator.negative();
    auto const reduce = [&common, flip](bignum const &n) {
        auto reduced =
            common == bignum{1} ? n : truncate_divide(n, common).first;
        return flip ? -reduced : reduced;
    };
    return rational{reduce(numerator), reduce(denominator)};
}

constexpr auto power(rational const &base, long long exponent) -> rational {
    // The size of the power in unsigned arithmetic, so the smallest
    // `long long` has one too.
    auto const size = exponent < 0
                          ? 0ULL - static_cast<unsigned long long>(exponent)
                          : static_cast<unsigned long long>(exponent);
    auto numerator = power(base.numerator(), size);
    auto denominator = power(base.denominator(), size);
    if (exponent >= 0) {
        return rational::in_lowest_terms(std::move(numerator),
                                         std::move(denominator));
    }
    // The reciprocal keeps the sign on the numerator.
    if (numerator.negative()) {
        return rational::in_lowest_terms(-denominator, -numerator);
    }
    return rational::in_lowest_terms(std::move(denominator),
                                     std::move(numerator));
}

constexpr auto rational::parse(std::string_view spelling, int radix)
    -> std::optional<rational> {
    auto const slash = spelling.find('/');
    if (slash == std::string_view::npos) {
        auto const integer = bignum::parse(spelling, radix);
        if (!integer) {
            return std::nullopt;
        }
        return rational{*integer};
    }
    auto const below = spelling.substr(slash + 1);
    if (below.starts_with('+') || below.starts_with('-') ||
        below.ends_with('.')) {
        return std::nullopt;
    }
    auto const numerator = bignum::parse(spelling.substr(0, slash), radix);
    auto const denominator = bignum::parse(below, radix);
    if (!numerator || !denominator || denominator->is_zero() ||
        spelling.substr(0, slash).ends_with('.')) {
        return std::nullopt;
    }
    return quotient(*numerator, *denominator);
}

namespace detail {

/// Returns true if @p v is a ratio.
[[nodiscard]] constexpr auto is_ratio(value const &v) -> bool {
    return std::holds_alternative<value_ratio>(v);
}

/// Returns true if @p v is a bignum.
[[nodiscard]] constexpr auto is_bignum(value const &v) -> bool {
    return std::holds_alternative<value_bignum>(v);
}

/// Returns true if @p v is a fixnum.
[[nodiscard]] constexpr auto is_fixnum(value const &v) -> bool {
    return std::holds_alternative<value_fixnum>(v);
}

/// Returns true if @p v is an integer: a fixnum or a bignum.
[[nodiscard]] constexpr auto is_integer(value const &v) -> bool {
    return is_fixnum(v) || is_bignum(v);
}

/// Returns true if @p v is a rational: an integer or a ratio.
[[nodiscard]] constexpr auto is_rational(value const &v) -> bool {
    return is_integer(v) || is_ratio(v);
}

/// Returns the integer @p v holds, to compute with.
/// @pre is_integer(v), and a bignum names one of @p store's
template <class Heap>
[[nodiscard]] constexpr auto integer_of(value const &v, Heap const &store)
    -> bignum {
    if (auto const *small = std::get_if<value_fixnum>(&v)) {
        return bignum{small->value};
    }
    auto const ref = std::get<value_bignum>(v).ref;
    return bignum::from_digits(ref.negative(), store.bignum_digits(ref));
}

/// Returns the integer @p n as a value: a fixnum if it is in the fixnum
/// range, and otherwise a bignum in @p store, or a diagnosed full digit
/// pool.
template <class Heap>
[[nodiscard]] constexpr auto integer_value(bignum const &n, Heap &store)
    -> foundation::result<value> {
    if (auto const small = n.to_fixnum()) {
        return value{value_fixnum{*small}};
    }
    return store.make_bignum(n.negative(), n.magnitude());
}

/// Returns the rational @p v holds, to compute with.
/// @pre is_rational(v), and a bignum or ratio names one of @p store's
template <class Heap>
[[nodiscard]] constexpr auto rational_of(value const &v, Heap const &store)
    -> rational {
    if (auto const *ratio = std::get_if<value_ratio>(&v)) {
        auto const &parts = store.ratio_parts(*ratio);
        return rational::in_lowest_terms(integer_of(parts.car, store),
                                         integer_of(parts.cdr, store));
    }
    return rational{integer_of(v, store)};
}

/// Returns the rational @p r as a value: an integer if its denominator is
/// one, and otherwise a ratio in @p store, or a diagnosed full store.
template <class Heap>
[[nodiscard]] constexpr auto rational_value(rational const &r, Heap &store)
    -> foundation::result<value> {
    auto numerator = integer_value(r.numerator(), store);
    if (r.is_integer() || !numerator.has_value()) {
        return numerator;
    }
    auto denominator = integer_value(r.denominator(), store);
    if (!denominator.has_value()) {
        return denominator;
    }
    return store.make_ratio(numerator.value(), denominator.value());
}

} // namespace detail

} // namespace smd::cl::eval

#endif
