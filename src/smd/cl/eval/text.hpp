// src/smd/cl/eval/text.hpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_TEXT_HPP
#define SRC_SMD_CL_EVAL_TEXT_HPP

#include <algorithm>
#include <optional>
#include <ranges>
#include <string_view>

/// The character repertoire, and the operations on characters and on runs
/// of characters that need neither a heap nor a machine.
///
/// A character is one byte, and its code is that byte read unsigned, so
/// CHAR-CODE-LIMIT is 256. Only the ASCII codes, 0 to 127, have a meaning
/// beyond their code: the letters are the 52 ASCII letters, the digits are
/// 0 to 9, and case maps one ASCII letter to the other. A code from 128 to
/// 255 is a byte of whatever the source text held, and is no letter and no
/// digit, where SBCL reads it as a Unicode character (DIV-0042).
namespace smd::cl::eval {

// ff3c3aac-5fa6-4288-8b69-15d1e201a5aa
/// One more than the largest character code.
inline constexpr int char_code_limit = 256;

/// Returns the code of @p c, from 0 to 255.
[[nodiscard]] constexpr auto char_code(char c) -> int {
    return static_cast<unsigned char>(c);
}

/// Returns true if @p c is an uppercase ASCII letter.
[[nodiscard]] constexpr auto is_upper(char c) -> bool {
    return c >= 'A' && c <= 'Z';
}

/// Returns true if @p c is a lowercase ASCII letter.
[[nodiscard]] constexpr auto is_lower(char c) -> bool {
    return c >= 'a' && c <= 'z';
}

/// Returns true if @p c is an ASCII letter.
[[nodiscard]] constexpr auto is_alpha(char c) -> bool {
    return is_upper(c) || is_lower(c);
}

/// Returns true if @p c is an ASCII letter or a decimal digit.
[[nodiscard]] constexpr auto is_alphanumeric(char c) -> bool {
    return is_alpha(c) || (c >= '0' && c <= '9');
}

/// Returns the uppercase form of @p c, or @p c if it has none.
[[nodiscard]] constexpr auto upcase(char c) -> char {
    return is_lower(c) ? static_cast<char>(c - 'a' + 'A') : c;
}

/// Returns the lowercase form of @p c, or @p c if it has none.
[[nodiscard]] constexpr auto downcase(char c) -> char {
    return is_upper(c) ? static_cast<char>(c - 'A' + 'a') : c;
}

/// Returns the weight of @p c as a digit in @p radix, from 2 to 36, or
/// nothing if it is not one. Letters of either case weigh 10 to 35.
[[nodiscard]] constexpr auto digit_weight(char c, int radix)
    -> std::optional<int> {
    int const weight = c >= '0' && c <= '9' ? c - '0'
                       : is_alpha(c)        ? downcase(c) - 'a' + 10
                                            : radix;
    if (weight >= radix) {
        return std::nullopt;
    }
    return weight;
}
// ff3c3aac-5fa6-4288-8b69-15d1e201a5aa end

// 27ae2ce5-2800-41f8-b660-fc12495d3bf2
/// The six comparisons CHAR= through CHAR>= make, and STRING= through
/// STRING>=, in the order their builtins are declared.
enum class text_order : unsigned char {
    equal,       ///< `=`
    not_equal,   ///< `/=`
    less,        ///< `<`
    greater,     ///< `>`
    not_greater, ///< `<=`
    not_less     ///< `>=`
};

/// The number of @ref text_order values.
inline constexpr int text_order_count = 6;

/// Returns the code @p c compares by: its own, or its lowercase form's when
/// @p fold, as SBCL's case-insensitive comparisons do.
[[nodiscard]] constexpr auto compared_code(char c, bool fold) -> int {
    return char_code(fold ? downcase(c) : c);
}

/// Returns true if codes @p left and @p right stand in @p order. For
/// @ref text_order::not_equal this is only the test of one pair.
[[nodiscard]] constexpr auto codes_in_order(text_order order, int left,
                                            int right) -> bool {
    switch (order) {
    case text_order::equal:
        return left == right;
    case text_order::not_equal:
        return left != right;
    case text_order::less:
        return left < right;
    case text_order::greater:
        return left > right;
    case text_order::not_greater:
        return left <= right;
    case text_order::not_less:
        return left >= right;
    }
    return false;
}

/// Returns true if @p chars stand in @p order, each against the next, or,
/// for @ref text_order::not_equal, each against every other.
template <std::ranges::random_access_range Chars>
    requires std::same_as<std::ranges::range_value_t<Chars>, char>
[[nodiscard]] constexpr auto chars_in_order(text_order order, bool fold,
                                            Chars const &chars) -> bool {
    auto const codes = chars | std::views::transform([fold](char c) {
                           return compared_code(c, fold);
                       });
    if (order == text_order::not_equal) {
        auto const repeated =
            std::views::iota(0, static_cast<int>(std::ranges::size(chars)));
        return std::ranges::none_of(repeated, [&codes](int i) {
            auto const later = codes | std::views::drop(i + 1);
            return std::ranges::find(later, codes[i]) != later.end();
        });
    }
    return std::ranges::all_of(codes | std::views::pairwise,
                               [order](auto const &pair) {
                                   auto const [left, right] = pair;
                                   return codes_in_order(order, left, right);
                               });
}

/// Compares @p left with @p right as STRING= through STRING>= do, and
/// returns what ANSI says such a comparison returns when it is true: the
/// index in @p left of the first character that differs, or the length of
/// the shorter when one is a prefix of the other. Returns nothing when the
/// comparison is false.
///
/// The index counts from the start of @p left; a caller comparing
/// substrings adds the substring's start. For @ref text_order::equal the
/// index is only a marker of truth.
[[nodiscard]] constexpr auto compare_text(text_order order, bool fold,
                                          std::string_view left,
                                          std::string_view right)
    -> std::optional<int> {
    auto const code = [fold](char c) { return compared_code(c, fold); };
    auto const [in_left, in_right] =
        std::ranges::mismatch(left, right, {}, code, code);
    int const index = static_cast<int>(in_left - left.begin());
    bool const left_done = in_left == left.end();
    bool const right_done = in_right == right.end();
    auto const when = [index](bool holds) {
        return holds ? std::optional<int>{index} : std::nullopt;
    };
    if (!left_done && !right_done) {
        return when(order != text_order::equal &&
                    codes_in_order(order, code(*in_left), code(*in_right)));
    }
    switch (order) {
    case text_order::equal:
        return when(left_done && right_done);
    case text_order::not_equal:
        return when(!(left_done && right_done));
    case text_order::less:
        return when(!right_done);
    case text_order::greater:
        return when(!left_done);
    case text_order::not_greater:
        return when(left_done);
    case text_order::not_less:
        return when(right_done);
    }
    return std::nullopt;
}
// 27ae2ce5-2800-41f8-b660-fc12495d3bf2 end

// 80f68aa4-2e9a-459c-99bf-8857a2d0c767
/// The case conversions STRING-UPCASE, STRING-DOWNCASE and
/// STRING-CAPITALIZE make.
enum class text_case : unsigned char {
    upcase,    ///< Every letter uppercase.
    downcase,  ///< Every letter lowercase.
    capitalize ///< Each word's first letter uppercase, the rest lowercase.
};

/// Returns the character at @p index of @p text after converting the
/// characters from @p start up to @p end to @p wanted, leaving the others
/// as they are.
///
/// A word is a run of letters and digits. The start of the converted region
/// starts a word, as it does in SBCL, so a word cut by @p start is
/// capitalized from the cut.
[[nodiscard]] constexpr auto converted_char(text_case wanted,
                                            std::string_view text, int start,
                                            int end, int index) -> char {
    char const c = text[index];
    if (index < start || index >= end) {
        return c;
    }
    switch (wanted) {
    case text_case::upcase:
        return upcase(c);
    case text_case::downcase:
        return downcase(c);
    case text_case::capitalize:
        return index == start || !is_alphanumeric(text[index - 1])
                   ? upcase(c)
                   : downcase(c);
    }
    return c;
}
// 80f68aa4-2e9a-459c-99bf-8857a2d0c767 end

} // namespace smd::cl::eval

#endif
