// src/smd/cl/eval/print.test.cpp                                 -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/print.hpp>
#include <smd/cl/eval/print.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

namespace {
using smd::cl::eval::bignum;
using smd::cl::eval::character_text;
using smd::cl::eval::float_text;
using smd::cl::eval::floating;
using smd::cl::eval::integer_text;
using smd::cl::eval::print_style;
using smd::cl::eval::rational;
using smd::cl::eval::rational_text;
using smd::cl::eval::string_text;
using smd::cl::eval::symbol_text;

constexpr print_style prin1{};
constexpr print_style princ{false, 10, false};

constexpr auto single(float x) { return float_text(floating::of_single(x)); }
constexpr auto double_(double x) { return float_text(floating::of_double(x)); }

constexpr auto integers_print_in_any_base() -> bool {
    return integer_text(bignum{0}, 10) == "0" &&
           integer_text(bignum{-17}, 10) == "-17" &&
           integer_text(bignum{255}, 16) == "FF" &&
           integer_text(bignum{-5}, 2) == "-101" &&
           integer_text(smd::cl::eval::power(bignum{2}, 70), 10) ==
               "1180591620717411303424" &&
           integer_text(smd::cl::eval::power(bignum{2}, 64), 2) ==
               "1" + std::string(64, '0') &&
           integer_text(bignum{35}, 36) == "Z";
}

constexpr auto rationals_mark_their_radix() -> bool {
    auto const half = rational::quotient(bignum{1}, bignum{2});
    return rational_text(rational{bignum{10}}, prin1) == "10" &&
           rational_text(rational{bignum{10}}, {true, 10, true}) == "10." &&
           rational_text(rational{bignum{5}}, {true, 2, true}) == "#b101" &&
           rational_text(rational{bignum{8}}, {true, 8, true}) == "#o10" &&
           rational_text(rational{bignum{10}}, {true, 3, true}) == "#3r101" &&
           rational_text(half, prin1) == "1/2" &&
           rational_text(half, {true, 10, true}) == "#10r1/2" &&
           rational_text(half, {true, 16, true}) == "#x1/2" &&
           rational_text(-half, {true, 16, false}) == "-1/2";
}

constexpr auto floats_print_as_sbcl_does() -> bool {
    return single(1.5F) == "1.5" && single(1e7F) == "1.0e7" &&
           single(9999999.0F) == "9999999.0" && single(1e-3F) == "0.001" &&
           single(9.999e-4F) == "9.999e-4" && single(1e10F) == "1.0e10" &&
           single(1.5e-5F) == "1.5e-5" &&
           single(12345678.0F) == "1.2345678e7" && single(0.1F) == "0.1" &&
           single(-0.0F) == "-0.0" && single(100.0F) == "100.0" &&
           single(123.456F) == "123.456" && double_(1.5) == "1.5d0" &&
           double_(1e10) == "1.0d10" && double_(0.001) == "0.001d0" &&
           double_(0.0) == "0.0d0" && double_(-2.5e-300) == "-2.5d-300";
}

constexpr auto characters_print_with_names() -> bool {
    return character_text('a', true) == "#\\a" &&
           character_text('a', false) == "a" &&
           character_text(' ', true) == "#\\ " &&
           character_text('\n', true) == "#\\Newline" &&
           character_text('\0', true) == "#\\Nul" &&
           character_text('\x1b', true) == "#\\Esc" &&
           character_text('\x7f', true) == "#\\Rubout" &&
           character_text('\x80', true) == "#\\U80" &&
           character_text('\\', true) == "#\\\\";
}

constexpr auto strings_escape_quotes() -> bool {
    return string_text("a\"b\\c", true) == "\"a\\\"b\\\\c\"" &&
           string_text("a\"b", false) == "a\"b" &&
           string_text("", true) == "\"\"";
}

constexpr auto symbols_print_bars_when_needed() -> bool {
    return symbol_text("FOO", true, prin1) == "FOO" &&
           symbol_text(":KEY", true, prin1) == ":KEY" &&
           symbol_text(":KEY", true, princ) == "KEY" &&
           symbol_text("abc", true, prin1) == "|abc|" &&
           symbol_text("abc", true, princ) == "abc" &&
           symbol_text("A B", true, prin1) == "|A B|" &&
           symbol_text("A|B", true, prin1) == "|A\\|B|" &&
           symbol_text("G1", false, prin1) == "#:G1" &&
           symbol_text("G1", false, princ) == "G1" &&
           symbol_text("1E5", true, prin1) == "|1E5|" &&
           symbol_text("1", true, prin1) == "|1|" &&
           symbol_text("1+", true, prin1) == "1+" &&
           symbol_text("+", true, prin1) == "+" &&
           symbol_text(".", true, prin1) == "|.|" &&
           symbol_text("A#B", true, prin1) == "|A#B|" &&
           symbol_text("", true, prin1) == "||" &&
           symbol_text("A", true, prin1) == "A" &&
           symbol_text("A", true, {true, 16, false}) == "|A|";
}
} // namespace

TEST_CASE("PrintTest - HeaderIsIdempotent") { REQUIRE(true); }

static_assert(integers_print_in_any_base());
static_assert(rationals_mark_their_radix());
static_assert(floats_print_as_sbcl_does());
static_assert(characters_print_with_names());
static_assert(strings_escape_quotes());
static_assert(symbols_print_bars_when_needed());

TEST_CASE("PrintTest - Spellings") {
    CHECK(integers_print_in_any_base());
    CHECK(rationals_mark_their_radix());
    CHECK(floats_print_as_sbcl_does());
    CHECK(characters_print_with_names());
    CHECK(strings_escape_quotes());
    CHECK(symbols_print_bars_when_needed());
}
