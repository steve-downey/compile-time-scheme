// src/smd/cl/eval/bignum.hpp                                     -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef SRC_SMD_CL_EVAL_BIGNUM_HPP
#define SRC_SMD_CL_EVAL_BIGNUM_HPP

#include <smd/cl/eval/text.hpp>
#include <smd/cl/foundation/trampoline.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <compare>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace smd::cl::eval {

// 091f9998-f84e-483a-8650-20db27bdfe07
/// One digit of a bignum's magnitude: base 2^32, so the product of two
/// digits plus two more fits in 64 bits and no step of the arithmetic below
/// can overflow.
using bignum_digit = std::uint32_t;

/// How many bits a @ref bignum_digit holds.
inline constexpr int bignum_digit_bits = 32;

/// An integer of any size, while it is being computed.
///
/// The magnitude is a vector of base-2^32 digits, least significant first,
/// with no most significant zero digit; zero has no digits and is never
/// negative. So every integer has one representation, and equality and
/// order are those of the value.
///
/// A `bignum` is transient: it lives in a C++ vector for the length of one
/// operation, which a constant evaluation allows because the vector frees
/// what it allocates before the evaluation ends. A result that outlives the
/// operation is a fixnum, or is copied into a heap's digit pool; see
/// @ref heap::make_bignum.
class bignum {
  public:
    /// Zero.
    constexpr bignum() = default;

    /// The integer @p n.
    constexpr explicit bignum(long long n);

    /// The integer whose sign is @p negative and whose magnitude has the
    /// digits @p magnitude, least significant first. Most significant zero
    /// digits are dropped, and zero is never negative.
    [[nodiscard]] static constexpr auto
    from_digits(bool negative, std::span<bignum_digit const> magnitude)
        -> bignum;

    /// The integer that @p spelling denotes in @p radix, from 2 to 36: an
    /// optional sign, then at least one digit, and in radix 10 an optional
    /// trailing decimal point, as the reader accepts. Nothing if the
    /// spelling is not an integer.
    [[nodiscard]] static constexpr auto parse(std::string_view spelling,
                                              int radix)
        -> std::optional<bignum>;

    /// Returns true if this integer is less than zero.
    [[nodiscard]] constexpr auto negative() const -> bool { return negative_; }

    /// Returns the digits of the magnitude, least significant first.
    [[nodiscard]] constexpr auto magnitude() const
        -> std::span<bignum_digit const> {
        return magnitude_;
    }

    /// Returns true if this integer is zero.
    [[nodiscard]] constexpr auto is_zero() const -> bool {
        return magnitude_.empty();
    }

    /// Returns true if this integer is odd.
    [[nodiscard]] constexpr auto is_odd() const -> bool {
        return !magnitude_.empty() && (magnitude_.front() & 1U) != 0;
    }

    /// Returns this integer as an `int`, if it is in the fixnum range.
    [[nodiscard]] constexpr auto to_fixnum() const -> std::optional<int>;

    /// Returns this integer's decimal digits, with a `-` if it is negative.
    [[nodiscard]] constexpr auto decimal() const -> std::string;

    /// Returns the integer with this one's magnitude and the other sign.
    [[nodiscard]] constexpr auto operator-() const -> bignum;

    // HIDDEN FRIEND
    friend constexpr auto operator==(bignum const &, bignum const &)
        -> bool = default;

    // HIDDEN FRIEND
    friend constexpr auto operator<=>(bignum const &a, bignum const &b)
        -> std::strong_ordering {
        return a.compare(b);
    }

    // HIDDEN FRIEND
    friend constexpr auto operator+(bignum const &a, bignum const &b)
        -> bignum {
        return a.plus(b);
    }

    // HIDDEN FRIEND
    friend constexpr auto operator-(bignum const &a, bignum const &b)
        -> bignum {
        return a.plus(-b);
    }

    // HIDDEN FRIEND
    friend constexpr auto operator*(bignum const &a, bignum const &b)
        -> bignum {
        return a.times(b);
    }

  private:
    using digits = std::vector<bignum_digit>;

    constexpr bignum(bool negative, digits magnitude);

    [[nodiscard]] constexpr auto compare(bignum const &other) const
        -> std::strong_ordering;
    [[nodiscard]] constexpr auto plus(bignum const &other) const -> bignum;
    [[nodiscard]] constexpr auto times(bignum const &other) const -> bignum;

    friend constexpr auto truncate_divide(bignum const &, bignum const &)
        -> std::pair<bignum, bignum>;

    bool negative_ = false; ///< The sign; false for zero.
    digits magnitude_{};    ///< Least significant digit first.
};

/// Divides @p number by @p divisor, truncating, and returns the quotient and
/// the remainder, which has the sign of @p number, as C++ division does.
///
/// Division is schoolbook long division in base 2: one shift, comparison and
/// subtraction per bit of @p number, so its cost is the number's bits times
/// the divisor's digits. A divisor of one digit takes the short path, one
/// step per digit, which is the one printing in decimal uses.
/// @pre !divisor.is_zero()
[[nodiscard]] constexpr auto truncate_divide(bignum const &number,
                                             bignum const &divisor)
    -> std::pair<bignum, bignum>;
// 091f9998-f84e-483a-8650-20db27bdfe07 end

// dbd7d2c5-e3b1-4ed2-b376-8c963b84d371
/// The four two-argument bitwise operations of LOGAND, LOGIOR, LOGXOR and
/// LOGEQV.
enum class bitwise : unsigned char { and_, ior, xor_, eqv };

/// Combines @p a and @p b bit by bit, as two's complement integers of
/// infinite width, the way CLHS 12.1.1.3.1 reads an integer.
///
/// Neither operand is sign-extended forever. Each is written in two's
/// complement over one digit more than the longer magnitude, so its top
/// digit is all copies of its sign bit, and every digit above that would be
/// the same. The result's digits above that width are @p how of the two
/// signs, which says the result's sign, and the digits below it are its two's
/// complement, which converts back to a sign and a magnitude.
[[nodiscard]] constexpr auto logical(bitwise how, bignum const &a,
                                     bignum const &b) -> bignum;

/// Returns the complement of @p n, every bit flipped: -n - 1.
[[nodiscard]] constexpr auto lognot(bignum const &n) -> bignum;

/// Returns the number of bits @p n needs in two's complement, not counting
/// the sign: that of @p n if it is not negative, and of its complement if it
/// is.
[[nodiscard]] constexpr auto integer_length(bignum const &n) -> long long;

/// Returns the number of one bits of @p n if it is not negative, and of zero
/// bits if it is, as LOGCOUNT counts them.
[[nodiscard]] constexpr auto logcount(bignum const &n) -> long long;

/// Returns bit @p index of @p n in two's complement. Above its magnitude,
/// every bit of a negative integer is one.
/// @pre index >= 0
[[nodiscard]] constexpr auto logbitp(long long index, bignum const &n) -> bool;

/// Returns @p n shifted @p count bits up, or down if @p count is negative,
/// as ASH shifts: n times two to the @p count, rounded toward negative
/// infinity. A shift down of a negative integer that drops one bits is one
/// more in size than the shift of its magnitude.
/// @pre count > std::numeric_limits<long long>::min()
[[nodiscard]] constexpr auto arithmetic_shift(bignum const &n, long long count)
    -> bignum;

/// Returns the greatest integer whose square is no more than @p n.
///
/// It is Newton's method on integers, driven by the trampoline: it starts
/// from a power of two no less than the root and takes the floor of the
/// mean of the estimate and @p n over the estimate until that stops falling.
/// Each step at least halves the error once the estimate is near the root,
/// so the steps are about the logarithm of the number of bits.
/// @pre !n.negative()
[[nodiscard]] constexpr auto isqrt(bignum const &n) -> bignum;

/// Returns @p base to the power @p exponent, by repeated squaring: one
/// squaring per bit of @p exponent, and one more multiplication per one bit.
/// The caller bounds the result, whose bits are about those of @p base times
/// @p exponent.
[[nodiscard]] constexpr auto power(bignum const &base,
                                   unsigned long long exponent) -> bignum;
// dbd7d2c5-e3b1-4ed2-b376-8c963b84d371 end

namespace detail {

/// A magnitude while it is computed: base-2^32 digits, least significant
/// first.
using magnitude_digits = std::vector<bignum_digit>;

/// Drops the most significant zero digits of @p digits.
constexpr auto trim(magnitude_digits digits) -> magnitude_digits {
    auto const top = std::ranges::find_if(
        digits | std::views::reverse, [](bignum_digit d) { return d != 0; });
    digits.erase(top.base(), digits.end());
    return digits;
}

/// Returns @p digits followed by zeros, @p size digits in all.
constexpr auto padded(std::span<bignum_digit const> digits, std::size_t size) {
    return std::views::concat(
        digits, std::views::repeat(bignum_digit{0}, size - digits.size()));
}

/// Compares two trimmed magnitudes.
constexpr auto compare_magnitudes(std::span<bignum_digit const> a,
                                  std::span<bignum_digit const> b)
    -> std::strong_ordering {
    if (a.size() != b.size()) {
        return a.size() <=> b.size();
    }
    return std::lexicographical_compare_three_way(a.rbegin(), a.rend(),
                                                  b.rbegin(), b.rend());
}

/// The digits a pass has written, and what it carries into the next digit.
struct carried_digits {
    magnitude_digits digits{}; ///< The digits so far.
    std::uint64_t carry = 0;   ///< The carry, or for a subtraction the borrow.
};

/// Returns the sum of two magnitudes.
constexpr auto add_magnitudes(std::span<bignum_digit const> a,
                              std::span<bignum_digit const> b)
    -> magnitude_digits {
    auto const size = std::max(a.size(), b.size());
    auto summed = std::ranges::fold_left(
        std::views::zip(padded(a, size), padded(b, size)), carried_digits{},
        [](carried_digits so_far, auto const &pair) {
            auto const [x, y] = pair;
            std::uint64_t const total =
                std::uint64_t{x} + std::uint64_t{y} + so_far.carry;
            so_far.digits.push_back(static_cast<bignum_digit>(total));
            so_far.carry = total >> bignum_digit_bits;
            return so_far;
        });
    if (summed.carry != 0) {
        summed.digits.push_back(static_cast<bignum_digit>(summed.carry));
    }
    return std::move(summed.digits);
}

/// Returns @p a less @p b.
/// @pre compare_magnitudes(a, b) is not less
constexpr auto subtract_magnitudes(std::span<bignum_digit const> a,
                                   std::span<bignum_digit const> b)
    -> magnitude_digits {
    auto differed = std::ranges::fold_left(
        std::views::zip(a, padded(b, a.size())), carried_digits{},
        [](carried_digits so_far, auto const &pair) {
            auto const [x, y] = pair;
            std::uint64_t const taken = std::uint64_t{y} + so_far.carry;
            bool const borrows = std::uint64_t{x} < taken;
            std::uint64_t const digit =
                (borrows ? std::uint64_t{1} << bignum_digit_bits : 0) + x -
                taken;
            so_far.digits.push_back(static_cast<bignum_digit>(digit));
            so_far.carry = borrows ? 1 : 0;
            return so_far;
        });
    return trim(std::move(differed.digits));
}

/// Returns the product of two magnitudes, by the schoolbook method: each
/// digit of @p a times each digit of @p b, so its cost is the product of
/// their lengths.
constexpr auto multiply_magnitudes(std::span<bignum_digit const> a,
                                   std::span<bignum_digit const> b)
    -> magnitude_digits {
    // Each row adds a digit of `a` times all of `b` into the product at that
    // digit's place, which is a write at another position: a scatter, so the
    // positions are indices.
    auto product = std::ranges::fold_left(
        std::views::enumerate(a), magnitude_digits(a.size() + b.size(), 0),
        [b](magnitude_digits sum, auto const &row) {
            auto const [place, x] = row;
            auto const carry = std::ranges::fold_left(
                std::views::enumerate(b), std::uint64_t{0},
                [&sum, place, x](std::uint64_t carried, auto const &column) {
                    auto const [offset, y] = column;
                    auto &cell = sum[place + offset];
                    std::uint64_t const total =
                        std::uint64_t{cell} + std::uint64_t{x} * y + carried;
                    cell = static_cast<bignum_digit>(total);
                    return total >> bignum_digit_bits;
                });
            sum[place + b.size()] = static_cast<bignum_digit>(carry);
            return sum;
        });
    return trim(std::move(product));
}

/// Returns @p a times @p factor plus @p addend, for one-digit factors and
/// addends, as reading digits does.
constexpr auto multiply_add_digit(std::span<bignum_digit const> a,
                                  bignum_digit factor, bignum_digit addend)
    -> magnitude_digits {
    auto scaled = std::ranges::fold_left(
        a, carried_digits{{}, addend},
        [factor](carried_digits so_far, bignum_digit x) {
            std::uint64_t const total =
                std::uint64_t{x} * factor + so_far.carry;
            so_far.digits.push_back(static_cast<bignum_digit>(total));
            so_far.carry = total >> bignum_digit_bits;
            return so_far;
        });
    if (scaled.carry != 0) {
        scaled.digits.push_back(static_cast<bignum_digit>(scaled.carry));
    }
    return trim(std::move(scaled.digits));
}

/// Divides @p a by the one digit @p divisor, from the most significant
/// digit down, and returns the quotient and the remainder.
/// @pre divisor != 0
constexpr auto divide_by_digit(std::span<bignum_digit const> a,
                               bignum_digit divisor)
    -> std::pair<magnitude_digits, bignum_digit> {
    auto divided = std::ranges::fold_left(
        a | std::views::reverse, carried_digits{},
        [divisor](carried_digits so_far, bignum_digit x) {
            std::uint64_t const current =
                (so_far.carry << bignum_digit_bits) | x;
            so_far.digits.push_back(
                static_cast<bignum_digit>(current / divisor));
            so_far.carry = current % divisor;
            return so_far;
        });
    std::ranges::reverse(divided.digits);
    return {trim(std::move(divided.digits)),
            static_cast<bignum_digit>(divided.carry)};
}

/// Returns @p a shifted one bit up, with @p bit as its new lowest bit.
constexpr auto shift_in_bit(std::span<bignum_digit const> a, bool bit)
    -> magnitude_digits {
    auto shifted = std::ranges::fold_left(
        a, carried_digits{{}, bit ? 1U : 0U},
        [](carried_digits so_far, bignum_digit x) {
            so_far.digits.push_back(static_cast<bignum_digit>(
                (std::uint64_t{x} << 1) | so_far.carry));
            so_far.carry = x >> (bignum_digit_bits - 1);
            return so_far;
        });
    if (shifted.carry != 0) {
        shifted.digits.push_back(static_cast<bignum_digit>(shifted.carry));
    }
    return std::move(shifted.digits);
}

/// The quotient being built by long division, and the running remainder.
struct long_division {
    magnitude_digits quotient{};  ///< Bits set so far.
    magnitude_digits remainder{}; ///< What is left to divide.
};

/// Divides magnitude @p a by magnitude @p b, one bit of @p a at a time from
/// the most significant: the remainder takes the next bit, and if it then
/// reaches @p b, @p b is subtracted from it and that bit of the quotient is
/// set.
/// @pre b is not empty
constexpr auto divide_magnitudes(std::span<bignum_digit const> a,
                                 std::span<bignum_digit const> b)
    -> long_division {
    if (b.size() == 1) {
        auto [quotient, remainder] = divide_by_digit(a, b.front());
        return {std::move(quotient), trim(magnitude_digits{remainder})};
    }
    auto const bits = static_cast<long long>(a.size()) * bignum_digit_bits;
    auto divided = std::ranges::fold_left(
        std::views::iota(0LL, bits) | std::views::reverse,
        long_division{magnitude_digits(a.size(), 0), {}},
        [a, b](long_division so_far, long long bit) {
            auto const word = static_cast<std::size_t>(bit / bignum_digit_bits);
            auto const shift = static_cast<int>(bit % bignum_digit_bits);
            so_far.remainder =
                shift_in_bit(so_far.remainder, ((a[word] >> shift) & 1U) != 0);
            if (compare_magnitudes(so_far.remainder, b) >= 0) {
                so_far.remainder = subtract_magnitudes(so_far.remainder, b);
                so_far.quotient[word] |= bignum_digit{1} << shift;
            }
            return so_far;
        });
    divided.quotient = trim(std::move(divided.quotient));
    return divided;
}

/// Returns @p n in two's complement over @p width digits.
/// @pre width is more than the number of digits of n's magnitude
constexpr auto twos_complement(bignum const &n, std::size_t width)
    -> magnitude_digits {
    if (!n.negative()) {
        return padded(n.magnitude(), width) | std::ranges::to<std::vector>();
    }
    // The complement of |n| - 1 is -n's two's complement.
    std::array const one{bignum_digit{1}};
    auto const less_one = subtract_magnitudes(n.magnitude(), one);
    return padded(less_one, width) | std::views::transform([](bignum_digit d) {
               return static_cast<bignum_digit>(~d);
           }) |
           std::ranges::to<std::vector>();
}

/// Returns the integer whose two's complement is @p digits, with every
/// digit above them all ones if @p negative and all zeros if not.
constexpr auto from_twos_complement(std::span<bignum_digit const> digits,
                                    bool negative) -> bignum {
    if (!negative) {
        return bignum::from_digits(false, digits);
    }
    auto const less_one =
        trim(digits | std::views::transform([](bignum_digit d) {
                 return static_cast<bignum_digit>(~d);
             }) |
             std::ranges::to<std::vector>());
    std::array const one{bignum_digit{1}};
    return bignum::from_digits(true, add_magnitudes(less_one, one));
}

/// Returns magnitude @p a shifted @p bits bits up.
constexpr auto shift_magnitude_up(std::span<bignum_digit const> a,
                                  long long bits) -> magnitude_digits {
    auto const words = static_cast<std::size_t>(bits / bignum_digit_bits);
    auto const shift = static_cast<int>(bits % bignum_digit_bits);
    // Digit i takes the low bits of the digit `words` below it, shifted up,
    // and the high bits of the one below that, shifted down; a read at
    // another position, so the index stays.
    auto const digit_at = [a](std::size_t i) -> std::uint64_t {
        return i < a.size() ? a[i] : 0;
    };
    return trim(
        std::views::iota(std::size_t{0}, a.size() + words + 1) |
        std::views::transform([&](std::size_t i) {
            auto const low = i >= words ? digit_at(i - words) : 0;
            auto const below = i >= words + 1 ? digit_at(i - words - 1) : 0;
            return static_cast<bignum_digit>(
                (low << shift) | (below >> (bignum_digit_bits - shift)));
        }) |
        std::ranges::to<std::vector>());
}

/// Returns magnitude @p a shifted @p bits bits down, the bits shifted out
/// dropped.
constexpr auto shift_magnitude_down(std::span<bignum_digit const> a,
                                    long long bits) -> magnitude_digits {
    auto const words = static_cast<std::size_t>(bits / bignum_digit_bits);
    auto const shift = static_cast<int>(bits % bignum_digit_bits);
    if (words >= a.size()) {
        return {};
    }
    auto const digit_at = [a](std::size_t i) -> std::uint64_t {
        return i < a.size() ? a[i] : 0;
    };
    return trim(
        std::views::iota(std::size_t{0}, a.size() - words) |
        std::views::transform([&](std::size_t i) {
            return static_cast<bignum_digit>(
                (digit_at(i + words) >> shift) |
                (digit_at(i + words + 1) << (bignum_digit_bits - shift)));
        }) |
        std::ranges::to<std::vector>());
}

/// Returns true if any of the lowest @p bits bits of magnitude @p a is one.
constexpr auto drops_ones(std::span<bignum_digit const> a, long long bits)
    -> bool {
    auto const words = static_cast<std::size_t>(bits / bignum_digit_bits);
    auto const shift = static_cast<int>(bits % bignum_digit_bits);
    if (std::ranges::any_of(a.first(std::min(words, a.size())),
                            [](bignum_digit d) { return d != 0; })) {
        return true;
    }
    auto const mask = (std::uint64_t{1} << shift) - 1;
    return words < a.size() && (a[words] & mask) != 0;
}

/// The state of Newton's method for an integer square root: the number and
/// the current estimate, which never falls below the root.
struct square_root {
    bignum n{};        ///< The number.
    bignum estimate{}; ///< No less than the root.
};

} // namespace detail

constexpr bignum::bignum(bool negative, digits magnitude)
    : negative_{negative && !magnitude.empty()},
      magnitude_{std::move(magnitude)} {}

constexpr bignum::bignum(long long n) {
    // The magnitude is computed in unsigned arithmetic, so the smallest
    // `long long` has one too, without the signed overflow of negating it.
    auto const size = n < 0 ? 0ULL - static_cast<unsigned long long>(n)
                            : static_cast<unsigned long long>(n);
    negative_ = n < 0;
    magnitude_ =
        detail::trim({static_cast<bignum_digit>(size),
                      static_cast<bignum_digit>(size >> bignum_digit_bits)});
}

constexpr auto bignum::from_digits(bool negative,
                                   std::span<bignum_digit const> magnitude)
    -> bignum {
    return bignum{negative,
                  detail::trim(digits(magnitude.begin(), magnitude.end()))};
}

constexpr auto bignum::parse(std::string_view spelling, int radix)
    -> std::optional<bignum> {
    bool const negative = spelling.starts_with('-');
    if (negative || spelling.starts_with('+')) {
        spelling.remove_prefix(1);
    }
    if (radix == 10 && spelling.ends_with('.')) {
        spelling.remove_suffix(1);
    }
    if (spelling.empty() || !std::ranges::all_of(spelling, [radix](char c) {
            return digit_weight(c, radix).has_value();
        })) {
        return std::nullopt;
    }
    auto magnitude = std::ranges::fold_left(
        spelling, digits{}, [radix](digits so_far, char c) {
            return detail::multiply_add_digit(
                so_far, static_cast<bignum_digit>(radix),
                static_cast<bignum_digit>(*digit_weight(c, radix)));
        });
    return bignum{negative, std::move(magnitude)};
}

constexpr auto bignum::to_fixnum() const -> std::optional<int> {
    if (magnitude_.size() > 1) {
        return std::nullopt;
    }
    long long const size = magnitude_.empty() ? 0 : magnitude_.front();
    long long const n = negative_ ? -size : size;
    if (n < std::numeric_limits<int>::min() ||
        n > std::numeric_limits<int>::max()) {
        return std::nullopt;
    }
    return static_cast<int>(n);
}

constexpr auto bignum::decimal() const -> std::string {
    if (is_zero()) {
        return "0";
    }
    // Each division by 10^9 takes off one chunk of nine decimal digits, and
    // removes at least 29 bits, so this many divisions leave zero.
    constexpr bignum_digit chunk = 1'000'000'000;
    auto const divisions = magnitude_.size() * bignum_digit_bits / 29 + 1;
    struct chunking {
        digits rest;                        ///< What is left to divide.
        std::vector<bignum_digit> chunks{}; ///< Least significant first.
    };
    auto const chunked = std::ranges::fold_left(
        std::views::iota(std::size_t{0}, divisions), chunking{magnitude_},
        [](chunking so_far, std::size_t) {
            auto [quotient, remainder] =
                detail::divide_by_digit(so_far.rest, chunk);
            so_far.rest = std::move(quotient);
            so_far.chunks.push_back(remainder);
            return so_far;
        });
    // The most significant chunk is written as it is, and every other one
    // with its leading zeros, nine digits.
    auto const significant =
        std::ranges::find_if(chunked.chunks | std::views::reverse,
                             [](bignum_digit c) { return c != 0; });
    auto const nine_digits = [](bignum_digit c) {
        return std::ranges::fold_left(
            std::views::iota(0, 9), std::string(9, '0'),
            [c](std::string text, int place) {
                auto const power = std::ranges::fold_left(
                    std::views::iota(0, 8 - place), bignum_digit{1},
                    [](bignum_digit p, int) { return p * 10; });
                text[static_cast<std::size_t>(place)] =
                    static_cast<char>('0' + c / power % 10);
                return text;
            });
    };
    auto const leading = nine_digits(*significant);
    std::string text = negative_ ? "-" : "";
    text += leading.substr(leading.find_first_not_of('0'));
    return std::ranges::fold_left(
        std::ranges::subrange(std::next(significant), chunked.chunks.rend()),
        std::move(text), [&nine_digits](std::string so_far, bignum_digit c) {
            so_far += nine_digits(c);
            return so_far;
        });
}

constexpr auto bignum::operator-() const -> bignum {
    return bignum{!negative_, magnitude_};
}

constexpr auto bignum::compare(bignum const &other) const
    -> std::strong_ordering {
    if (negative_ != other.negative_) {
        return negative_ ? std::strong_ordering::less
                         : std::strong_ordering::greater;
    }
    auto const by_size =
        detail::compare_magnitudes(magnitude_, other.magnitude_);
    return negative_ ? 0 <=> by_size : by_size;
}

constexpr auto bignum::plus(bignum const &other) const -> bignum {
    if (negative_ == other.negative_) {
        return bignum{negative_,
                      detail::add_magnitudes(magnitude_, other.magnitude_)};
    }
    // Opposite signs: the larger magnitude less the smaller, with the sign
    // of the larger.
    if (detail::compare_magnitudes(magnitude_, other.magnitude_) >= 0) {
        return bignum{negative_, detail::subtract_magnitudes(magnitude_,
                                                             other.magnitude_)};
    }
    return bignum{other.negative_,
                  detail::subtract_magnitudes(other.magnitude_, magnitude_)};
}

constexpr auto bignum::times(bignum const &other) const -> bignum {
    return bignum{negative_ != other.negative_,
                  detail::multiply_magnitudes(magnitude_, other.magnitude_)};
}

constexpr auto truncate_divide(bignum const &number, bignum const &divisor)
    -> std::pair<bignum, bignum> {
    auto divided =
        detail::divide_magnitudes(number.magnitude_, divisor.magnitude_);
    return {bignum{number.negative_ != divisor.negative_,
                   std::move(divided.quotient)},
            bignum{number.negative_, std::move(divided.remainder)}};
}

constexpr auto logical(bitwise how, bignum const &a, bignum const &b)
    -> bignum {
    auto const width = std::max(a.magnitude().size(), b.magnitude().size()) + 1;
    auto const combine = [how](bignum_digit x, bignum_digit y) {
        switch (how) {
        case bitwise::and_:
            return static_cast<bignum_digit>(x & y);
        case bitwise::ior:
            return static_cast<bignum_digit>(x | y);
        case bitwise::xor_:
            return static_cast<bignum_digit>(x ^ y);
        case bitwise::eqv:
            break;
        }
        return static_cast<bignum_digit>(~(x ^ y));
    };
    auto const x = detail::twos_complement(a, width);
    auto const y = detail::twos_complement(b, width);
    auto const fill = [](bignum const &n) {
        return n.negative() ? ~bignum_digit{0} : bignum_digit{0};
    };
    bool const negative = combine(fill(a), fill(b)) != 0;
    return detail::from_twos_complement(
        std::views::zip_transform(combine, x, y) |
            std::ranges::to<std::vector>(),
        negative);
}

constexpr auto lognot(bignum const &n) -> bignum { return -n - bignum{1}; }

constexpr auto integer_length(bignum const &n) -> long long {
    auto const bits = n.negative() ? lognot(n) : n;
    auto const digits = bits.magnitude();
    if (digits.empty()) {
        return 0;
    }
    return static_cast<long long>(digits.size() - 1) * bignum_digit_bits +
           std::bit_width(digits.back());
}

constexpr auto logcount(bignum const &n) -> long long {
    auto const bits = n.negative() ? lognot(n) : n;
    return std::ranges::fold_left(bits.magnitude(), 0LL,
                                  [](long long so_far, bignum_digit d) {
                                      return so_far + std::popcount(d);
                                  });
}

constexpr auto logbitp(long long index, bignum const &n) -> bool {
    // A negative integer's bits are the complements of its complement's.
    auto const bits = n.negative() ? lognot(n) : n;
    auto const digits = bits.magnitude();
    auto const word = static_cast<std::size_t>(index / bignum_digit_bits);
    bool const set = word < digits.size() &&
                     ((digits[word] >> (index % bignum_digit_bits)) & 1U) != 0;
    return set != n.negative();
}

constexpr auto arithmetic_shift(bignum const &n, long long count) -> bignum {
    if (count >= 0) {
        return bignum::from_digits(
            n.negative(), detail::shift_magnitude_up(n.magnitude(), count));
    }
    auto const shifted = bignum::from_digits(
        false, detail::shift_magnitude_down(n.magnitude(), -count));
    if (!n.negative()) {
        return shifted;
    }
    // Rounding toward negative infinity: a negative integer that drops one
    // bits goes one further from zero.
    bool const dropped = detail::drops_ones(n.magnitude(), -count);
    return -(dropped ? shifted + bignum{1} : shifted);
}

constexpr auto isqrt(bignum const &n) -> bignum {
    if (n.is_zero()) {
        return n;
    }
    detail::square_root state{
        n, arithmetic_shift(bignum{1}, (integer_length(n) + 1) / 2)};
    (void)foundation::trampoline(
        state, std::numeric_limits<int>::max(), [](detail::square_root &at) {
            auto next = arithmetic_shift(
                at.estimate + truncate_divide(at.n, at.estimate).first, -1);
            if (next >= at.estimate) {
                return foundation::step_status::done;
            }
            at.estimate = std::move(next);
            return foundation::step_status::running;
        });
    return std::move(state.estimate);
}

constexpr auto power(bignum const &base, unsigned long long exponent)
    -> bignum {
    // From the most significant bit of the exponent down: square what there
    // is, and multiply by the base where the bit is one.
    return std::ranges::fold_left(
        std::views::iota(0, std::bit_width(exponent)) | std::views::reverse,
        bignum{1}, [&base, exponent](bignum so_far, int bit) {
            so_far = so_far * so_far;
            return ((exponent >> bit) & 1U) != 0 ? so_far * base : so_far;
        });
}

} // namespace smd::cl::eval

#endif
