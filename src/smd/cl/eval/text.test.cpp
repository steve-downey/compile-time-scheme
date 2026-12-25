// src/smd/cl/eval/text.test.cpp                                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/text.hpp>
#include <smd/cl/eval/text.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string_view>

using smd::cl::eval::char_code;
using smd::cl::eval::chars_in_order;
using smd::cl::eval::compare_text;
using smd::cl::eval::converted_char;
using smd::cl::eval::digit_weight;
using smd::cl::eval::downcase;
using smd::cl::eval::is_alpha;
using smd::cl::eval::is_alphanumeric;
using smd::cl::eval::text_case;
using smd::cl::eval::text_order;
using smd::cl::eval::upcase;

namespace {

// ------------------------------------------------------------------
// The repertoire: codes are unsigned bytes, and only ASCII has case
// ------------------------------------------------------------------

constexpr auto codes_are_unsigned_bytes() -> bool {
    return char_code('a') == 97 && char_code('\0') == 0 &&
           char_code(static_cast<char>(233)) == 233;
}

constexpr auto case_maps_ascii_letters_only() -> bool {
    char const high = static_cast<char>(233);
    return upcase('a') == 'A' && downcase('Z') == 'z' && upcase('5') == '5' &&
           downcase('[') == '[' && upcase(high) == high && !is_alpha(high) &&
           !is_alphanumeric(high) && is_alphanumeric('7');
}

constexpr auto digits_weigh_by_radix() -> bool {
    return digit_weight('7', 10) == 7 && digit_weight('f', 16) == 15 &&
           digit_weight('F', 16) == 15 && digit_weight('z', 36) == 35 &&
           !digit_weight('2', 2) && !digit_weight('-', 36);
}

// ------------------------------------------------------------------
// CHAR= and its relatives
// ------------------------------------------------------------------

constexpr auto chars_compare_each_with_the_next() -> bool {
    std::string_view const rising = "abc";
    std::string_view const level = "aab";
    return chars_in_order(text_order::less, false, rising) &&
           !chars_in_order(text_order::less, false, level) &&
           chars_in_order(text_order::not_greater, false, level) &&
           chars_in_order(text_order::equal, false, std::string_view{"a"});
}

// CHAR/= asks that no two be equal, not only neighbours.
constexpr auto not_equal_compares_every_pair() -> bool {
    return chars_in_order(text_order::not_equal, false,
                          std::string_view{"abc"}) &&
           !chars_in_order(text_order::not_equal, false,
                           std::string_view{"aba"});
}

// Case is folded to lowercase, as SBCL does: `_` falls between the
// uppercase and lowercase letters, so the choice shows.
constexpr auto folding_is_to_lowercase() -> bool {
    return chars_in_order(text_order::equal, true, std::string_view{"aA"}) &&
           chars_in_order(text_order::less, true, std::string_view{"_a"}) &&
           chars_in_order(text_order::less, true, std::string_view{"_A"});
}

// ------------------------------------------------------------------
// STRING= and its relatives
// ------------------------------------------------------------------

constexpr auto a_true_comparison_returns_the_mismatch() -> bool {
    return compare_text(text_order::less, false, "abc", "abe") == 2 &&
           compare_text(text_order::less, false, "ab", "abc") == 2 &&
           compare_text(text_order::not_equal, false, "abc", "abe") == 2 &&
           compare_text(text_order::not_greater, false, "abc", "abc") == 3 &&
           compare_text(text_order::greater, false, "abc", "ab") == 2;
}

constexpr auto a_false_comparison_returns_nothing() -> bool {
    return !compare_text(text_order::less, false, "abc", "abc") &&
           !compare_text(text_order::greater, false, "ab", "abc") &&
           !compare_text(text_order::equal, false, "abc", "ab") &&
           !compare_text(text_order::not_equal, false, "abc", "abc");
}

constexpr auto equality_needs_equal_lengths() -> bool {
    return compare_text(text_order::equal, false, "", "").has_value() &&
           compare_text(text_order::equal, true, "abc", "ABC").has_value() &&
           !compare_text(text_order::equal, false, "abc", "ABC");
}

// ------------------------------------------------------------------
// The case conversions
// ------------------------------------------------------------------

constexpr auto convert(text_case wanted, std::string_view text, int start,
                       int end, int index) -> char {
    return converted_char(wanted, text, start, end, index);
}

constexpr auto conversion_keeps_outside_its_bounds() -> bool {
    return convert(text_case::upcase, "abc", 1, 2, 0) == 'a' &&
           convert(text_case::upcase, "abc", 1, 2, 1) == 'B' &&
           convert(text_case::upcase, "abc", 1, 2, 2) == 'c';
}

// A word is a run of letters and digits, and the start of the region
// starts a word.
constexpr auto capitalizing_starts_each_word() -> bool {
    std::string_view const text = "3rd time-OUT";
    return convert(text_case::capitalize, text, 0, 12, 0) == '3' &&
           convert(text_case::capitalize, text, 0, 12, 1) == 'r' &&
           convert(text_case::capitalize, text, 0, 12, 4) == 'T' &&
           convert(text_case::capitalize, text, 0, 12, 9) == 'O' &&
           convert(text_case::capitalize, text, 0, 12, 10) == 'u' &&
           convert(text_case::capitalize, "abc", 1, 3, 1) == 'B';
}

} // namespace

static_assert(codes_are_unsigned_bytes());
static_assert(case_maps_ascii_letters_only());
static_assert(digits_weigh_by_radix());
static_assert(chars_compare_each_with_the_next());
static_assert(not_equal_compares_every_pair());
static_assert(folding_is_to_lowercase());
static_assert(a_true_comparison_returns_the_mismatch());
static_assert(a_false_comparison_returns_nothing());
static_assert(equality_needs_equal_lengths());
static_assert(conversion_keeps_outside_its_bounds());
static_assert(capitalizing_starts_each_word());

TEST_CASE("TextTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("TextTest - Repertoire") {
    CHECK(codes_are_unsigned_bytes());
    CHECK(case_maps_ascii_letters_only());
    CHECK(digits_weigh_by_radix());
}

TEST_CASE("TextTest - CharacterComparisons") {
    CHECK(chars_compare_each_with_the_next());
    CHECK(not_equal_compares_every_pair());
    CHECK(folding_is_to_lowercase());
}

TEST_CASE("TextTest - StringComparisons") {
    CHECK(a_true_comparison_returns_the_mismatch());
    CHECK(a_false_comparison_returns_nothing());
    CHECK(equality_needs_equal_lengths());
}

TEST_CASE("TextTest - CaseConversion") {
    CHECK(conversion_keeps_outside_its_bounds());
    CHECK(capitalizing_starts_each_word());
}
