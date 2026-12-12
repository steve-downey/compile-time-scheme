// src/smd/cl/conformance/corpus.test.cpp                          -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/corpus.hpp>
#include <smd/cl/conformance/corpus.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/macroexpand/expand.hpp>
#include <smd/cl/reader/read.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <ranges>
#include <span>
#include <utility>
#include <variant>

using smd::cl::conformance::ansi_test_adapted;
using smd::cl::conformance::satisfies;
using smd::cl::conformance::spec_derived;

namespace {
template <auto const &Table, std::size_t Index>
constexpr bool verified_base_case = [] {
    static_assert(satisfies(Table[Index]));
    return true;
}();
} // namespace
static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<ansi_test_adapted, I> && ...);
}(std::make_index_sequence<ansi_test_adapted.size()>{}));
static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<spec_derived, I> && ...);
}(std::make_index_sequence<spec_derived.size()>{}));

TEST_CASE("CorpusTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CorpusTest - AnsiTestAdapted") {
    for (auto const &c : ansi_test_adapted) {
        INFO(c.name);
        INFO(c.origin);
        CHECK(satisfies(c));
    }
}

TEST_CASE("CorpusTest - SpecDerived") {
    for (auto const &c : spec_derived) {
        INFO(c.name);
        INFO(c.origin);
        CHECK(satisfies(c));
    }
}

namespace {
// Each program gets an independent constant-evaluation budget. Growing the
// corpus must not spend one compiler-wide expression budget on every case.
template <std::size_t Index>
constexpr bool verified_function_case = [] {
    static_assert(satisfies(smd::cl::conformance::function_values[Index]));
    return true;
}();
} // namespace

static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_function_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::function_values.size()>{}));

TEST_CASE("CorpusTest - FunctionValues") {
    std::ranges::for_each(smd::cl::conformance::function_values,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.origin);
                              CHECK(satisfies(c));
                          });
}

namespace {
template <std::size_t Index>
constexpr bool verified_optional_case = [] {
    static_assert(satisfies(smd::cl::conformance::optional_rest[Index]));
    return true;
}();
} // namespace

static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_optional_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::optional_rest.size()>{}));

TEST_CASE("CorpusTest - OptionalAndRest") {
    std::ranges::for_each(smd::cl::conformance::optional_rest,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

namespace {
template <std::size_t Index>
constexpr bool verified_keyword_case = [] {
    static_assert(satisfies(smd::cl::conformance::keyword_aux[Index]));
    return true;
}();
} // namespace
static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_keyword_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::keyword_aux.size()>{}));

TEST_CASE("CorpusTest - KeywordAndAux") {
    std::ranges::for_each(smd::cl::conformance::keyword_aux, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(satisfies(c));
    });
}

namespace {
template <std::size_t Index>
constexpr bool verified_lexical_case = [] {
    static_assert(satisfies(smd::cl::conformance::lexical_bindings[Index]));
    return true;
}();
} // namespace
static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_lexical_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::lexical_bindings.size()>{}));

TEST_CASE("CorpusTest - LexicalBindings") {
    std::ranges::for_each(smd::cl::conformance::lexical_bindings,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

TEST_CASE("CorpusTest - SpecialVariables") {
    std::ranges::for_each(smd::cl::conformance::special_variables,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

namespace {
template <std::size_t Index>
constexpr bool verified_special_case = [] {
    static_assert(satisfies(smd::cl::conformance::special_variables[Index]));
    return true;
}();
} // namespace
static_assert([]<std::size_t... Indices>(std::index_sequence<Indices...>) {
    return (verified_special_case<Indices> && ...);
}(std::make_index_sequence<smd::cl::conformance::special_variables.size()>{}));

TEST_CASE("CorpusTest - HostConditionals") {
    std::ranges::for_each(smd::cl::conformance::host_conditionals,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::host_conditionals, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::host_conditionals.size()>{}));

TEST_CASE("CorpusTest - BackquoteAndGensym") {
    std::ranges::for_each(smd::cl::conformance::backquote_gensym,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::backquote_gensym, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::backquote_gensym.size()>{}));

TEST_CASE("CorpusTest - MacroFunctions") {
    std::ranges::for_each(smd::cl::conformance::macro_functions,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::macro_functions, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::macro_functions.size()>{}));

TEST_CASE("CorpusTest - MacroIntegration") {
    std::ranges::for_each(smd::cl::conformance::macro_integration,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::macro_integration, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::macro_integration.size()>{}));

namespace {
using unchanged_table = smd::cl::symbol::symbol_table<int, int, int, 128, 1024>;
using unchanged_tree =
    smd::cl::reader::datum_tree<smd::cl::conformance::default_datum_nodes,
                                smd::cl::conformance::default_datum_list>;

/// True if @p tree uses no macro: no host macro head anywhere, no DEFMACRO
/// and no backquote. Quoted occurrences count too; this errs toward skipping.
auto macro_free(unchanged_tree const &tree, unchanged_table const &symbols)
    -> bool {
    constexpr std::array names{"WHEN", "UNLESS", "AND",    "OR",
                               "COND", "CASE",   "RETURN", "DEFMACRO"};
    return std::ranges::none_of(tree.nodes(), [&](auto const &node) {
        if (auto const *leaf =
                std::get_if<smd::cl::reader::datum_atom>(&node)) {
            auto const *name = std::get_if<smd::cl::reader::datum_symbol>(leaf);
            return name != nullptr &&
                   std::ranges::find(names, symbols.name(name->id)) !=
                       names.end();
        }
        return std::get<unchanged_tree::branch_type>(node).tag ==
               smd::cl::reader::datum_branch::backquote;
    });
}

/// Counts @p table's top-level forms that use no macro, and fails a check
/// for each one that expansion changes.
auto check_unchanged(std::span<smd::cl::conformance::corpus_case const> table)
    -> int {
    int checked = 0;
    std::ranges::for_each(table, [&](auto const &c) {
        unchanged_table symbols;
        auto next = smd::cl::conformance::detail::skip_between_forms(
            smd::cl::reader::cursor{c.source},
            smd::cl::reader::standard_readtable);
        // An unfold over the case's top-level forms.
        (void)smd::cl::foundation::trampoline(
            next, static_cast<int>(c.source.size()) + 1,
            [&](smd::cl::reader::cursor &cur) {
                if (cur.empty()) {
                    return smd::cl::foundation::step_status::done;
                }
                auto const read = smd::cl::reader::read_datum<
                    smd::cl::conformance::default_datum_nodes,
                    smd::cl::conformance::default_datum_list>(cur, symbols);
                if (!read.has_value()) {
                    return smd::cl::foundation::step_status::done;
                }
                auto const &form = read.value().value;
                if (macro_free(form, symbols)) {
                    ++checked;
                    auto const expanded =
                        smd::cl::macroexpand::expand(form, symbols);
                    INFO(c.name);
                    REQUIRE(expanded.has_value());
                    CHECK(expanded.value().root() == form.root());
                    CHECK(std::ranges::equal(expanded.value().nodes(),
                                             form.nodes()));
                }
                cur = smd::cl::conformance::detail::skip_between_forms(
                    read.value().rest, smd::cl::reader::standard_readtable);
                return smd::cl::foundation::step_status::running;
            });
    });
    return checked;
}
} // namespace

// Expansion is the identity on every corpus form that uses no macro, so the
// integrated pipeline elaborates exactly what the reader produced for them.
TEST_CASE("CorpusTest - ExpansionLeavesMacroFreeProgramsUnchanged") {
    namespace corpus = smd::cl::conformance;
    std::array const tables{
        std::span<corpus::corpus_case const>{corpus::ansi_test_adapted},
        std::span<corpus::corpus_case const>{corpus::spec_derived},
        std::span<corpus::corpus_case const>{corpus::function_values},
        std::span<corpus::corpus_case const>{corpus::optional_rest},
        std::span<corpus::corpus_case const>{corpus::keyword_aux},
        std::span<corpus::corpus_case const>{corpus::lexical_bindings},
        std::span<corpus::corpus_case const>{corpus::special_variables},
        std::span<corpus::corpus_case const>{corpus::host_conditionals},
        std::span<corpus::corpus_case const>{corpus::backquote_gensym},
        std::span<corpus::corpus_case const>{corpus::macro_functions},
        std::span<corpus::corpus_case const>{corpus::macro_integration},
        std::span<corpus::corpus_case const>{corpus::nonlocal_control}};
    int const checked = std::ranges::fold_left(
        tables | std::views::transform(check_unchanged), 0, std::plus<>{});
    INFO("macro-free forms checked: " << checked);
    CHECK(checked > 300);
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::nonlocal_control, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::nonlocal_control.size()>{}));

TEST_CASE("CorpusTest - NonlocalControl") {
    std::ranges::for_each(smd::cl::conformance::nonlocal_control,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::multiple_values, I> &&
            ...);
}(std::make_index_sequence<smd::cl::conformance::multiple_values.size()>{}));

TEST_CASE("CorpusTest - MultipleValues") {
    std::ranges::for_each(smd::cl::conformance::multiple_values,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}

static_assert([]<std::size_t... I>(std::index_sequence<I...>) {
    return (verified_base_case<smd::cl::conformance::conditions, I> && ...);
}(std::make_index_sequence<smd::cl::conformance::conditions.size()>{}));

TEST_CASE("CorpusTest - Conditions") {
    std::ranges::for_each(smd::cl::conformance::conditions, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(satisfies(c));
    });
}
