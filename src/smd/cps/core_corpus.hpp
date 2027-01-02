// src/smd/cps/core_corpus.hpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CORE_CORPUS_HPP
#define SRC_SMD_CPS_CORE_CORPUS_HPP

#include <smd/cl/conformance/corpus.hpp>
#include <smd/cps/compile_program.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <numeric>
#include <ranges>
#include <span>
#include <string>
#include <string_view>

/// Which entries of the conformance corpus the compiler supports.
///
/// Reading and elaborating an entry takes the compiler about half a second,
/// and most entries are not supported, so the tests do not find out during
/// constant evaluation. They are listed here, and core_corpus.test.cpp checks
/// at runtime that the list is exact.
namespace smd::cps {

/// One table of the corpus.
struct corpus_table {
    std::string_view name;                               ///< Its name.
    std::span<cl::conformance::corpus_case const> cases; ///< Its entries.
    /// The positions of the supported ones: numbers and inclusive ranges,
    /// ascending, separated by single spaces.
    std::string_view supported;
};

/// Every table.
inline constexpr std::array corpus_tables = std::to_array<corpus_table>({
    {"ansi_test_adapted", cl::conformance::ansi_test_adapted,
     "0-15 20-22 24-34"},
    {"spec_derived", cl::conformance::spec_derived, "0-31 38"},
    {"function_values", cl::conformance::function_values, "0 4-6 33"},
    {"optional_rest", cl::conformance::optional_rest, ""},
    {"keyword_aux", cl::conformance::keyword_aux, "34 50"},
    {"lexical_bindings", cl::conformance::lexical_bindings, "0-4 6-12 44-46"},
    {"special_variables", cl::conformance::special_variables, ""},
    {"host_conditionals", cl::conformance::host_conditionals,
     "0-16 18-20 23-25 28-29"},
    {"backquote_gensym", cl::conformance::backquote_gensym, "0-6 9-10 16-21"},
    {"macro_functions", cl::conformance::macro_functions, ""},
    {"macro_integration", cl::conformance::macro_integration,
     "0-3 5-6 12-18 20-27 29"},
    {"nonlocal_control", cl::conformance::nonlocal_control, ""},
    {"multiple_values", cl::conformance::multiple_values, ""},
    {"conditions", cl::conformance::conditions, "103"},
    {"restarts", cl::conformance::restarts, ""},
    {"list_sequences", cl::conformance::list_sequences,
     "15-19 21 23-25 28-29 31 33-35 41"},
    {"list_library", cl::conformance::list_library,
     "3-5 8 11-13 17-18 24-25 27 31"},
    {"characters_and_strings", cl::conformance::characters_and_strings,
     "0-6 12-14 16-18 20-25 27-42 44-73 76-79 83-85 135 137 "
     "150-152 154"},
    {"string_sequences", cl::conformance::string_sequences,
     "53-54 57 60-61 65-67"},
    {"vectors", cl::conformance::vectors, "0-23 28-30 33 45-46 48-59 63 137"},
    {"places", cl::conformance::places,
     "7 11 17-20 23 25-28 30-35 38-43 55 58 73 76 79-83 88 90 "
     "96-99 108-111 113 123"},
    {"place_macros", cl::conformance::place_macros,
     "8-21 32-34 57-61 72-74 81 87-88 93 99-100 108-109 113-114"},
    {"destructive_sequences", cl::conformance::destructive_sequences,
     "103-104 106"},
    {"integer_arithmetic", cl::conformance::integer_arithmetic,
     "0-3 5-8 10-13 17-21 23-27 29-32 34 36-37 39-42 44-48 51-57 "
     "92-98 100 124-130 134-141"},
    {"bignums", cl::conformance::bignums,
     "0-20 22-34 36-60 74-81 88-91 94 115-116"},
    {"ratios", cl::conformance::ratios,
     "0-15 19-69 80-82 84-87 100-105 115-120"},
    {"integer_functions", cl::conformance::integer_functions,
     "0-10 13-19 21-28 31-47 51-55 57-80 82-86 88-102 104-112 "
     "114-128"},
    {"floats", cl::conformance::floats,
     "4-21 27-33 41-91 96-103 106 110-117 128-131 147 153 "
     "158-176 181-191"},
    {"value_printer", cl::conformance::value_printer, "120-121"},
    {"float_functions", cl::conformance::float_functions,
     "25-31 33-34 36-45 48-51 54-78 83-84 87-101 103-124 126-128 "
     "131-132 134-137 156-169 173 176-181 183-190 195-196 203 "
     "207-209 211 238 240-243 247"},
});

/// Spells the positions below @p count for which @p supported holds, in the
/// form that @ref corpus_table lists them.
template <class Predicate>
[[nodiscard]] constexpr auto spell_supported(int count, Predicate supported)
    -> std::string;

/// Whether an entry takes more than the compiler's default budget for one
/// constant evaluation: the square root of a large integer, functions of a
/// float that need many digits, and floats near the smallest, for which one
/// literal is enough.
[[nodiscard]] constexpr auto is_costly(std::string_view name) -> bool;

/// How many entries are supported.
[[nodiscard]] consteval auto count_supported() -> int;

/// The supported entries of every table, in order.
[[nodiscard]] consteval auto list_supported();

/// The program of one supported entry, as a tag.
template <int Entry>
struct corpus_program {
    static constexpr auto operator()() -> std::string_view;
};

namespace detail {

/// An inclusive range of positions.
struct position_range {
    int first{};
    int last{};
};

/// Reads one word of @ref corpus_table::supported.
template <class Word>
[[nodiscard]] constexpr auto read_range(Word const &word) -> position_range;

/// Calls @p visit with each supported entry of every table.
template <class Visit>
constexpr auto for_each_supported(Visit visit) -> void;

} // namespace detail

} // namespace smd::cps

template <class Predicate>
constexpr auto smd::cps::spell_supported(int count, Predicate supported)
    -> std::string {
    auto const positions = std::views::iota(0, count);
    std::string text;
    std::ranges::for_each(
        positions | std::views::chunk_by([&](int before, int after) {
            return supported(before) && supported(after);
        }) | std::views::filter([&](auto const &run) {
            return supported(run.front());
        }),
        [&](auto const &run) {
            text += text.empty() ? "" : " ";
            text += detail::to_decimal(run.front());
            if (run.front() != run.back()) {
                text += '-' + detail::to_decimal(run.back());
            }
        });
    return text;
}

constexpr auto smd::cps::is_costly(std::string_view name) -> bool {
    constexpr std::array<std::string_view, 20> costly{
        "isqrt.bignum",
        "isqrt.bignum-below",
        "minusp.tiny-double",
        "float.narrow-underflow",
        "sqrt.subnormal",
        "exp.subnormal-double",
        "exp.least-double",
        "log.subnormal",
        "sin.tiny",
        "sin.subnormal",
        "cos.subnormal",
        "asin.subnormal",
        "atan.underflow",
        "atan.negative-underflow",
        "atan.subnormal",
        "sinh.subnormal",
        "tanh.subnormal",
        "scale-float.double-truncates",
        "float-digits.subnormal",
        "float-precision.subnormal",
    };
    return std::ranges::contains(costly, name);
}

template <class Word>
constexpr auto smd::cps::detail::read_range(Word const &word)
    -> position_range {
    auto const append = [](int number, char digit) {
        return 10 * number + (digit - '0');
    };
    auto const dash = std::ranges::find(word, '-');
    int const first = std::accumulate(word.begin(), dash, 0, append);
    return {first, dash == word.end()
                       ? first
                       : std::accumulate(dash + 1, word.end(), 0, append)};
}

template <class Visit>
constexpr auto smd::cps::detail::for_each_supported(Visit visit) -> void {
    std::ranges::for_each(corpus_tables, [&](corpus_table const &table) {
        std::ranges::for_each(
            table.supported | std::views::split(' '), [&](auto const &word) {
                auto const [first, last] = read_range(word);
                std::ranges::for_each(
                    std::views::iota(first, last + 1),
                    [&](int position) { visit(table.cases[position]); });
            });
    });
}

consteval auto smd::cps::count_supported() -> int {
    int count = 0;
    detail::for_each_supported(
        [&](cl::conformance::corpus_case const &) { ++count; });
    return count;
}

consteval auto smd::cps::list_supported() {
    std::array<cl::conformance::corpus_case const *, count_supported()> all{};
    detail::for_each_supported(
        [&, next = all.begin()](
            cl::conformance::corpus_case const &entry) mutable {
            *next++ = &entry;
        });
    return all;
}

namespace smd::cps {
/// The supported entries of every table, in order.
inline constexpr auto supported_entries = list_supported();
} // namespace smd::cps

template <int Entry>
constexpr auto smd::cps::corpus_program<Entry>::operator()()
    -> std::string_view {
    return supported_entries[Entry]->source;
}

#endif
