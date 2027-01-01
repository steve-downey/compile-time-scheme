// src/smd/cl/eval/print.hpp                                      -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_PRINT_HPP
#define SRC_SMD_CL_EVAL_PRINT_HPP

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/condition.hpp>
#include <smd/cl/eval/floating.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/rational.hpp>
#include <smd/cl/eval/text.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/reader/number.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

/// The printer of values: the text PRIN1 and PRINC write for each object
/// `cl` has, as CLHS 22.1.3 describes it.
///
/// `cl` has no streams, so the text is a C++ string, which the machine
/// copies into the heap's string pool as PRIN1-TO-STRING's result. The
/// printer reads the heap and the symbol table and never writes either, and
/// it calls no function of the program's, so it runs to completion in one
/// machine step.
namespace smd::cl::eval {

// d8ffd55e-4fba-463d-877b-065448f5a3b7
/// Returns true if @p op writes text with the printer, so that the
/// machine runs it with the printer variables' values.
[[nodiscard]] constexpr auto prints(builtin_op op) -> bool {
    return op == builtin_op::prin1_to_string ||
           op == builtin_op::princ_to_string ||
           op == builtin_op::write_to_string || op == builtin_op::format_;
}

/// Returns true if @p op is one of the stream functions, which the machine
/// runs because they write to, read or change a stream in the heap.
[[nodiscard]] constexpr auto streams(builtin_op op) -> bool {
    constexpr std::array ops{builtin_op::make_string_output_stream,
                             builtin_op::get_output_stream_string,
                             builtin_op::write_string,
                             builtin_op::write_line,
                             builtin_op::write_char,
                             builtin_op::terpri,
                             builtin_op::fresh_line,
                             builtin_op::prin1,
                             builtin_op::princ,
                             builtin_op::print,
                             builtin_op::write_,
                             builtin_op::streamp,
                             builtin_op::output_stream_p,
                             builtin_op::input_stream_p,
                             builtin_op::open_stream_p,
                             builtin_op::close};
    return std::ranges::contains(ops, op);
}

/// Returns the global value of the printer variable named @p name when
/// the program has given it none: 10 for `*PRINT-BASE*` and NIL for
/// `*PRINT-RADIX*`. The machine asks only when a variable has no binding
/// and no global value, as it asks @ref detail::unbound_constant, so the
/// two cost nothing until a program names one.
[[nodiscard]] constexpr auto print_variable_default(std::string_view name,
                                                    standard_symbols known)
    -> std::optional<value> {
    if (name == "*PRINT-BASE*") {
        return value{value_fixnum{10}};
    }
    if (name == "*PRINT-RADIX*") {
        return nil_value(known);
    }
    return std::nullopt;
}

/// The printer variables that decide how an object is written.
struct print_style {
    bool escape = true; ///< `*print-escape*`: PRIN1 if true, PRINC if not.
    int base = 10;      ///< `*print-base*`, from 2 to 36.
    bool radix = false; ///< `*print-radix*`: mark the base of a rational.
};

/// Returns the digits of @p n in @p base, from 2 to 36, with a `-` if it is
/// negative and the letters above 9 in uppercase.
/// @pre 2 <= base <= 36
[[nodiscard]] constexpr auto integer_text(bignum const &n, int base)
    -> std::string;

/// Returns the text @p style writes for the rational @p r: an integer, or a
/// ratio as numerator, `/` and denominator, each in the style's base. With
/// `*print-radix*`, a rational in base 2, 8 or 16 is marked `#b`, `#o` or
/// `#x`, one in another base `#Nr`, except that an integer in base 10 is
/// marked by a trailing decimal point instead.
/// @pre 2 <= style.base <= 36
[[nodiscard]] constexpr auto rational_text(rational const &r, print_style style)
    -> std::string;

/// Returns the text PRIN1 writes for @p x, as SBCL writes it: the shortest
/// decimal that reads back as @p x, in free format with a decimal point
/// when its magnitude is from 10^-3 to below 10^7, and otherwise one digit
/// before the point and an exponent. A single-float, the format of
/// *read-default-float-format*, has no exponent marker in free format and
/// `e` otherwise; a double-float always has `d`.
[[nodiscard]] constexpr auto float_text(floating const &x) -> std::string;

/// Returns the text that writes the character @p c: with @p escape, `#\`
/// and the character or its name, as SBCL names the control characters,
/// and otherwise the character itself.
[[nodiscard]] constexpr auto character_text(char c, bool escape) -> std::string;

/// Returns the text that writes a string of the characters @p s: with
/// @p escape, between double quotes, with a backslash before each double
/// quote and backslash, and otherwise the characters themselves.
[[nodiscard]] constexpr auto string_text(std::string_view s, bool escape)
    -> std::string;

/// Returns the text that writes the symbol named @p name in @p style.
///
/// PRINC writes the name, without a keyword's colon. PRIN1 writes a
/// keyword with its colon, an uninterned symbol with `#:`, and a name the
/// reader would not read back as this symbol between bars: one that is
/// empty or all dots, has a lowercase letter, whitespace, a macro
/// character, a `#`, a `:` or an escape character, or reads as a number in
/// the style's base or in decimal.
[[nodiscard]] constexpr auto symbol_text(std::string_view name, bool interned,
                                         print_style style) -> std::string;
// d8ffd55e-4fba-463d-877b-065448f5a3b7 end

// 798b0921-6ac7-4630-b620-67834f3fcbdd
/// Returns the text that writes @p object in @p style, or a diagnosed error
/// if the text would be longer than @p limit characters.
///
/// A list or a vector is a tree, and the printer walks it with an explicit
/// stack of what remains to write, driven by the trampoline, so its depth
/// costs no C++ stack. A list whose cdr chain returns to itself has no end,
/// and neither has one that contains itself; `*print-circle*` is not
/// supported, so the printer writes until its text passes @p limit and
/// then fails. The machine passes the size of the string pool, since no
/// longer text could become a string.
///
/// A list of two elements whose first is QUOTE or FUNCTION is written `'x`
/// or `#'x`, as SBCL's pretty printer writes it.
template <class Heap, class SymbolTable>
[[nodiscard]] constexpr auto print_value(value const &object, Heap const &store,
                                         SymbolTable const &symbols,
                                         print_style style, int limit)
    -> foundation::result<std::string>;
// 798b0921-6ac7-4630-b620-67834f3fcbdd end

// 88584745-1ad4-4976-b4a3-e924e862a281
/// Why FORMAT failed: a control string or argument list it cannot follow,
/// which the machine signals as an ERROR, or text too long to keep, which
/// is a plain error, as a full string pool is.
struct format_failure {
    char const *message = ""; ///< What went wrong.
    bool storage = false;     ///< The text outgrew the string pool.
};

/// Returns what `(format nil control argument...)` returns, as text.
///
/// The directives are `~A` and `~S`, which write their argument as PRINC
/// and PRIN1 do in @p style; `~D`, `~B`, `~O`, `~X` and `~nR`, which write
/// an integer in base 10, 2, 8, 16 or n with no radix mark, and any other
/// argument as `~A` does in base 10; `~%`, a newline; `~&`, a newline unless
/// the text already ends with one, or is empty and @p line_start says the
/// destination is at the start of a line; `~~`, a tilde; and a tilde
/// at the end of a line, which skips the newline and the whitespace after
/// it. No directive takes the colon or at-sign modifier, and only `~R`
/// takes a parameter, the base, which it needs; English and Roman numerals
/// are not written. The control string is read again at each call.
/// Arguments left over are ignored, as CLHS 22.3 allows.
template <class Heap, class SymbolTable>
[[nodiscard]] constexpr auto
format_text(std::string_view control, std::span<value const> arguments,
            Heap const &store, SymbolTable const &symbols, print_style style,
            int limit, bool line_start = true)
    -> std::expected<std::string, format_failure>;
// 88584745-1ad4-4976-b4a3-e924e862a281 end

namespace detail {

/// The digits, in order of value, of every base the printer writes.
inline constexpr std::string_view digit_characters =
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";

/// The largest power of a base that one bignum digit holds, and how many
/// digits of the base it is.
struct digit_chunk {
    std::uint64_t power = 1; ///< base^places.
    int places = 0;          ///< How many digits of the base.
};

/// Returns the largest power of @p base below 2^32.
[[nodiscard]] constexpr auto chunk_of(int base) -> digit_chunk {
    constexpr std::uint64_t limit = std::uint64_t{1} << bignum_digit_bits;
    return std::ranges::fold_left(
        std::views::iota(0, bignum_digit_bits), digit_chunk{},
        [base](digit_chunk so_far, int) {
            if (so_far.power * static_cast<std::uint64_t>(base) >= limit) {
                return so_far;
            }
            return digit_chunk{so_far.power * static_cast<std::uint64_t>(base),
                               so_far.places + 1};
        });
}

/// Returns @p chunk written in @p base as exactly @p places digits.
[[nodiscard]] constexpr auto chunk_text(std::uint64_t chunk, int base,
                                        int places) -> std::string {
    auto const written = std::ranges::fold_left(
        std::views::iota(0, places), std::pair{std::string{}, chunk},
        [base](std::pair<std::string, std::uint64_t> so_far, int) {
            so_far.first.push_back(digit_characters[static_cast<std::size_t>(
                so_far.second % static_cast<std::uint64_t>(base))]);
            so_far.second /= static_cast<std::uint64_t>(base);
            return so_far;
        });
    return std::string(written.first.rbegin(), written.first.rend());
}

/// The control characters' names, as SBCL writes them, by code.
inline constexpr std::array<std::string_view, 32> control_names{
    "Nul",       "Soh", "Stx",     "Etx", "Eot",  "Enq",    "Ack", "Bel",
    "Backspace", "Tab", "Newline", "Vt",  "Page", "Return", "So",  "Si",
    "Dle",       "Dc1", "Dc2",     "Dc3", "Dc4",  "Nak",    "Syn", "Etb",
    "Can",       "Em",  "Sub",     "Esc", "Fs",   "Gs",     "Rs",  "Us"};

/// Returns true if PRIN1 must write the symbol name @p name between bars.
[[nodiscard]] constexpr auto needs_bars(std::string_view name, int base)
    -> bool {
    constexpr std::string_view special = " ()'\";`,|\\#:";
    auto const odd = [special](char c) {
        return is_lower(c) || char_code(c) <= 32 || char_code(c) >= 127 ||
               special.contains(c);
    };
    return name.empty() ||
           std::ranges::all_of(name, [](char c) { return c == '.'; }) ||
           std::ranges::any_of(name, odd) ||
           reader::classify_number(name, base).cls !=
               reader::number_class::none ||
           reader::classify_number(name, 10).cls != reader::number_class::none;
}

/// One piece of a printing still to be written.
struct print_object {
    value object{}; ///< An object to write whole.
};

/// The rest of a list after an element: a space and the next element, a
/// dot and a final atom, or the closing parenthesis.
struct print_rest {
    value rest{}; ///< What follows the element just written.
};

/// Fixed text to write once what was pushed above it has been written: a
/// dotted list's closing parenthesis, or the end of an unreadable object.
struct print_literal {
    std::string_view text{}; ///< The text.
};

/// A printing in progress.
struct printing {
    std::string text{}; ///< What has been written so far.
    /// What remains to write, the next piece last.
    std::vector<std::variant<print_object, print_rest, print_literal>>
        pending{};
    bool too_long = false; ///< The text passed its limit.
};

/// Returns the two-element list's abbreviation prefix if @p cell is
/// `(quote x)` or `(function x)`, which SBCL writes `'x` and `#'x`.
template <class Heap, class SymbolTable>
[[nodiscard]] constexpr auto abbreviation(cons_cell const &cell,
                                          Heap const &store,
                                          SymbolTable const &symbols)
    -> std::optional<std::string_view> {
    auto const *head = std::get_if<value_symbol>(&cell.car);
    auto const *rest = std::get_if<value_cons>(&cell.cdr);
    if (head == nullptr || rest == nullptr || !symbols.is_interned(head->id)) {
        return std::nullopt;
    }
    auto const *end = std::get_if<value_symbol>(&store.cell(rest->ref).cdr);
    if (end == nullptr || symbols.name(end->id) != "NIL") {
        return std::nullopt;
    }
    auto const name = symbols.name(head->id);
    if (name == "QUOTE") {
        return "'";
    }
    if (name == "FUNCTION") {
        return "#'";
    }
    return std::nullopt;
}

/// Writes one piece of a printing: an atom's text, or a list's or vector's
/// opening and the pieces that remain of it.
template <class Heap, class SymbolTable>
struct print_step {
    Heap const *store;
    SymbolTable const *symbols;
    print_style style;
    printing *state;

    /// Writes @p cell's elements from the first, after @p opening.
    constexpr auto open(std::string_view opening, cons_cell const &cell) const
        -> void {
        state->text += opening;
        state->pending.emplace_back(print_rest{cell.cdr});
        state->pending.emplace_back(print_object{cell.car});
    }

    constexpr auto operator()(print_rest const &piece) const -> void {
        if (auto const *next = std::get_if<value_cons>(&piece.rest)) {
            open(" ", store->cell(next->ref));
            return;
        }
        auto const *end = std::get_if<value_symbol>(&piece.rest);
        if (end != nullptr && symbols->name(end->id) == "NIL") {
            state->text += ")";
            return;
        }
        state->text += " . ";
        state->pending.emplace_back(print_literal{")"});
        state->pending.emplace_back(print_object{piece.rest});
    }

    constexpr auto operator()(print_literal const &piece) const -> void {
        state->text += piece.text;
    }

    constexpr auto operator()(print_object const &piece) const -> void {
        std::visit(*this, piece.object);
    }

    constexpr auto operator()(value_fixnum n) const -> void {
        state->text += rational_text(rational{bignum{n.value}}, style);
    }
    constexpr auto operator()(value_bignum const &n) const -> void {
        state->text += rational_text(rational_of(value{n}, *store), style);
    }
    constexpr auto operator()(value_ratio const &r) const -> void {
        state->text += rational_text(rational_of(value{r}, *store), style);
    }
    constexpr auto operator()(value_single_float x) const -> void {
        state->text += float_text(*float_of(value{x}));
    }
    constexpr auto operator()(value_double_float x) const -> void {
        state->text += float_text(*float_of(value{x}));
    }
    constexpr auto operator()(value_character c) const -> void {
        state->text += character_text(c.value, style.escape);
    }
    constexpr auto operator()(value_string const &s) const -> void {
        state->text += string_text(store->string(s.ref), style.escape);
    }
    constexpr auto operator()(value_symbol s) const -> void {
        state->text +=
            symbol_text(symbols->name(s.id), symbols->is_interned(s.id), style);
    }
    constexpr auto operator()(value_cons const &c) const -> void {
        auto const &cell = store->cell(c.ref);
        if (auto const prefix = abbreviation(cell, *store, *symbols)) {
            state->text += *prefix;
            state->pending.emplace_back(print_object{
                store->cell(std::get<value_cons>(cell.cdr).ref).car});
            return;
        }
        open("(", cell);
    }
    constexpr auto operator()(value_vector const &v) const -> void {
        auto const &elements = store->cell(v.cell).cdr;
        if (auto const *first = std::get_if<value_cons>(&elements)) {
            open("#(", store->cell(first->ref));
            return;
        }
        state->text += "#()";
    }
    constexpr auto operator()(value_function const &f) const -> void {
        auto const *op = std::get_if<builtin_op>(&f.target);
        if (op == nullptr) {
            state->text += "#<FUNCTION>";
            return;
        }
        auto const named = std::ranges::find(builtins, *op, &builtin_entry::op);
        state->text += "#<FUNCTION ";
        state->text += named->name;
        state->text += ">";
    }
    constexpr auto operator()(value_condition const &c) const -> void {
        state->text += "#<";
        state->text += condition_types[static_cast<std::size_t>(c.type)].name;
        state->text += ">";
    }
    constexpr auto operator()(value_restart const &r) const -> void {
        state->text += "#<RESTART ";
        state->pending.emplace_back(print_literal{">"});
        state->pending.emplace_back(print_object{store->cell(r.cell).car});
    }
    constexpr auto operator()(value_stream const & /*stream*/) const -> void {
        state->text += "#<STRING-OUTPUT-STREAM>";
    }
};

} // namespace detail

constexpr auto integer_text(bignum const &n, int base) -> std::string {
    if (n.is_zero()) {
        return "0";
    }
    auto const chunk = detail::chunk_of(base);
    // Each division by the chunk takes off at least 26 bits, since the
    // chunk is more than 2^32 / 36, so this many divisions leave zero.
    auto const divisions = n.magnitude().size() * bignum_digit_bits / 26 + 1;
    struct chunking {
        detail::magnitude_digits rest;       ///< What is left to divide.
        std::vector<std::uint64_t> chunks{}; ///< Least significant first.
    };
    auto const chunked = std::ranges::fold_left(
        std::views::iota(std::size_t{0}, divisions),
        chunking{detail::magnitude_digits(n.magnitude().begin(),
                                          n.magnitude().end())},
        [&chunk](chunking so_far, std::size_t) {
            auto [quotient, remainder] = detail::divide_by_digit(
                so_far.rest, static_cast<bignum_digit>(chunk.power));
            so_far.rest = std::move(quotient);
            so_far.chunks.push_back(remainder);
            return so_far;
        });
    // The most significant chunk is written without its leading zeros, and
    // every other one with them.
    auto chunks =
        chunked.chunks | std::views::reverse |
        std::views::drop_while([](std::uint64_t c) { return c == 0; });
    auto const leading =
        detail::chunk_text(*chunks.begin(), base, chunk.places);
    std::string text = n.negative() ? "-" : "";
    text += leading.substr(leading.find_first_not_of('0'));
    return std::ranges::fold_left(
        chunks | std::views::drop(1), std::move(text),
        [base, &chunk](std::string so_far, std::uint64_t c) {
            return so_far + detail::chunk_text(c, base, chunk.places);
        });
}

constexpr auto rational_text(rational const &r, print_style style)
    -> std::string {
    std::string const prefix =
        !style.radix || (style.base == 10 && r.is_integer()) ? ""
        : style.base == 2                                    ? "#b"
        : style.base == 8                                    ? "#o"
        : style.base == 16                                   ? "#x"
                           : "#" + bignum{style.base}.decimal() + "r";
    std::string text = prefix + integer_text(r.numerator(), style.base);
    if (!r.is_integer()) {
        return text + "/" + integer_text(r.denominator(), style.base);
    }
    return style.radix && style.base == 10 ? text + "." : text;
}

constexpr auto float_text(floating const &x) -> std::string {
    bool const single = x.format() == float_format::single;
    std::string const sign = x.negative() ? "-" : "";
    std::string const suffix = single ? "" : "d0";
    if (x.is_zero()) {
        return sign + "0.0" + suffix;
    }
    auto const [digits, exponent] = shortest_digits(x);
    auto const size = std::ssize(digits);
    if (exponent >= -3 && exponent < 7) {
        if (exponent < 0) {
            return sign + "0." +
                   std::string(static_cast<std::size_t>(-exponent - 1), '0') +
                   digits + suffix;
        }
        auto const whole = static_cast<std::size_t>(exponent + 1);
        std::string const before =
            size > exponent ? digits.substr(0, whole)
                            : digits + std::string(whole - digits.size(), '0');
        std::string const after =
            size > exponent + 1 ? digits.substr(whole) : std::string{"0"};
        return sign + before + "." + after + suffix;
    }
    std::string const rest = size > 1 ? digits.substr(1) : "0";
    return sign + digits.substr(0, 1) + "." + rest + (single ? "e" : "d") +
           bignum{exponent}.decimal();
}

constexpr auto character_text(char c, bool escape) -> std::string {
    if (!escape) {
        return std::string(1, c);
    }
    int const code = char_code(c);
    if (code < 32) {
        return "#\\" +
               std::string{
                   detail::control_names[static_cast<std::size_t>(code)]};
    }
    if (code == 127) {
        return "#\\Rubout";
    }
    if (code > 127) {
        return "#\\U" +
               detail::chunk_text(static_cast<std::uint64_t>(code), 16, 2);
    }
    return "#\\" + std::string(1, c);
}

constexpr auto string_text(std::string_view s, bool escape) -> std::string {
    if (!escape) {
        return std::string{s};
    }
    return std::ranges::fold_left(s, std::string{"\""},
                                  [](std::string text, char c) {
                                      if (c == '"' || c == '\\') {
                                          text.push_back('\\');
                                      }
                                      text.push_back(c);
                                      return text;
                                  }) +
           "\"";
}

constexpr auto symbol_text(std::string_view name, bool interned,
                           print_style style) -> std::string {
    bool const keyword = interned && name.size() > 1 && name.front() == ':';
    std::string_view const body = keyword ? name.substr(1) : name;
    if (!style.escape) {
        return std::string{body};
    }
    std::string const prefix = keyword ? ":" : interned ? "" : "#:";
    if (!detail::needs_bars(body, style.base)) {
        return prefix + std::string{body};
    }
    return std::ranges::fold_left(body, prefix + "|",
                                  [](std::string text, char c) {
                                      if (c == '|' || c == '\\') {
                                          text.push_back('\\');
                                      }
                                      text.push_back(c);
                                      return text;
                                  }) +
           "|";
}

template <class Heap, class SymbolTable>
constexpr auto print_value(value const &object, Heap const &store,
                           SymbolTable const &symbols, print_style style,
                           int limit) -> foundation::result<std::string> {
    detail::printing state{};
    state.pending.emplace_back(detail::print_object{object});
    (void)foundation::trampoline(
        state, std::numeric_limits<int>::max(), [&](detail::printing &at) {
            auto piece = std::move(at.pending.back());
            at.pending.pop_back();
            std::visit(detail::print_step<Heap, SymbolTable>{&store, &symbols,
                                                             style, &at},
                       piece);
            at.too_long = std::ssize(at.text) > limit;
            return at.too_long || at.pending.empty()
                       ? foundation::step_status::done
                       : foundation::step_status::running;
        });
    if (state.too_long) {
        return foundation::parse_error{{}, "printed text is too long"};
    }
    return std::move(state.text);
}

namespace detail {

/// A FORMAT call in progress.
struct formatting {
    std::size_t at = 0;   ///< The next character of the control string.
    std::size_t used = 0; ///< How many arguments have been written.
    std::string text{};   ///< What has been written so far.
    std::optional<format_failure> failure{}; ///< Why it stopped early.
};

/// Returns the base the directive @p directive writes an integer in, if
/// it is one of the integer directives other than `~R`.
[[nodiscard]] constexpr auto integer_directive_base(char directive)
    -> std::optional<int> {
    switch (upcase(directive)) {
    case 'D':
        return 10;
    case 'B':
        return 2;
    case 'O':
        return 8;
    case 'X':
        return 16;
    default:
        return std::nullopt;
    }
}

} // namespace detail

template <class Heap, class SymbolTable>
constexpr auto format_text(std::string_view control,
                           std::span<value const> arguments, Heap const &store,
                           SymbolTable const &symbols, print_style style,
                           int limit, bool line_start)
    -> std::expected<std::string, format_failure> {
    detail::formatting state{};
    auto const fail = [&state](char const *message) {
        state.failure = format_failure{message, false};
        return foundation::step_status::done;
    };
    // Writes the next argument as @p how prints it, or fails for want of one.
    auto const write = [&](print_style how) {
        if (state.used >= arguments.size()) {
            return fail("format: not enough arguments");
        }
        auto printed =
            print_value(arguments[state.used++], store, symbols, how, limit);
        if (!printed.has_value()) {
            state.failure = format_failure{"printed text is too long", true};
            return foundation::step_status::done;
        }
        state.text += printed.value();
        return foundation::step_status::running;
    };
    auto const plain = print_style{false, 10, false};
    auto const step = [&](detail::formatting &at) -> foundation::step_status {
        if (at.at >= control.size()) {
            return foundation::step_status::done;
        }
        char const c = control[at.at++];
        if (c != '~') {
            at.text.push_back(c);
            return foundation::step_status::running;
        }
        std::size_t const digits = std::min(
            control.find_first_not_of("0123456789", at.at), control.size());
        std::string_view const parameter =
            control.substr(at.at, digits - at.at);
        at.at = digits;
        if (at.at >= control.size()) {
            return fail("format: the control string ends inside a directive");
        }
        char const directive = control[at.at++];
        if (directive == ':' || directive == '@') {
            return fail("format: directive modifiers are not implemented");
        }
        if (!parameter.empty() && upcase(directive) != 'R') {
            return fail("format: directive parameters are not implemented");
        }
        auto const integer = [&](int base) {
            if (at.used < arguments.size() &&
                detail::is_integer(arguments[at.used])) {
                return write(print_style{false, base, false});
            }
            return write(plain);
        };
        switch (upcase(directive)) {
        case 'A':
            return write(print_style{false, style.base, style.radix});
        case 'S':
            return write(print_style{true, style.base, style.radix});
        case 'R': {
            auto const base = reader::classify_number(parameter, 10);
            if (parameter.empty()) {
                return fail("format: ~R without a base is not implemented");
            }
            if (base.cls != reader::number_class::fixnum || base.value < 2 ||
                base.value > 36) {
                return fail("format: ~R needs a base from 2 to 36");
            }
            return integer(base.value);
        }
        case '%':
            at.text.push_back('\n');
            return foundation::step_status::running;
        case '&':
            if (at.text.empty() ? !line_start : at.text.back() != '\n') {
                at.text.push_back('\n');
            }
            return foundation::step_status::running;
        case '~':
            at.text.push_back('~');
            return foundation::step_status::running;
        case '\n':
            at.at = std::min(control.find_first_not_of(" \t", at.at),
                             control.size());
            return foundation::step_status::running;
        default:
            if (auto const base = detail::integer_directive_base(directive)) {
                return integer(*base);
            }
            return fail("format: unknown directive");
        }
    };
    (void)foundation::trampoline(
        state, std::numeric_limits<int>::max(), [&](detail::formatting &at) {
            auto const status = step(at);
            if (!at.failure && std::ssize(at.text) > limit) {
                at.failure = format_failure{"printed text is too long", true};
            }
            return at.failure ? foundation::step_status::done : status;
        });
    if (state.failure) {
        return std::unexpected(*state.failure);
    }
    return std::move(state.text);
}

} // namespace smd::cl::eval

#endif
