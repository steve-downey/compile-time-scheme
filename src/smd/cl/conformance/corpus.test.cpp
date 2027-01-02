// src/smd/cl/conformance/corpus.test.cpp                          -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/corpus.hpp>
#include <smd/cl/conformance/corpus.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <smd/cl/conformance/compiled_driver.hpp>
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
using smd::cl::conformance::spec_derived;

namespace {
// Every case is checked by the compiler in corpus_slice.test.cpp. Here each
// one runs in the driver that compiled_driver.cpp compiles once, so this
// unit compiles neither the elaborator nor the machine. It still compiles
// the reader and the expander, for the check below that expansion leaves a
// macro-free form unchanged.
auto runs_as_expected(smd::cl::conformance::corpus_case const &c) -> bool {
    return smd::cl::conformance::satisfies(
        c, smd::cl::conformance::run_program(c.source));
}
} // namespace

TEST_CASE("CorpusTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CorpusTest - AnsiTestAdapted") {
    for (auto const &c : ansi_test_adapted) {
        INFO(c.name);
        INFO(c.origin);
        CHECK(runs_as_expected(c));
    }
}

TEST_CASE("CorpusTest - SpecDerived") {
    for (auto const &c : spec_derived) {
        INFO(c.name);
        INFO(c.origin);
        CHECK(runs_as_expected(c));
    }
}

TEST_CASE("CorpusTest - FunctionValues") {
    std::ranges::for_each(smd::cl::conformance::function_values,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.origin);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - OptionalAndRest") {
    std::ranges::for_each(smd::cl::conformance::optional_rest,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - KeywordAndAux") {
    std::ranges::for_each(smd::cl::conformance::keyword_aux, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(runs_as_expected(c));
    });
}

TEST_CASE("CorpusTest - LexicalBindings") {
    std::ranges::for_each(smd::cl::conformance::lexical_bindings,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - SpecialVariables") {
    std::ranges::for_each(smd::cl::conformance::special_variables,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - HostConditionals") {
    std::ranges::for_each(smd::cl::conformance::host_conditionals,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - BackquoteAndGensym") {
    std::ranges::for_each(smd::cl::conformance::backquote_gensym,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - MacroFunctions") {
    std::ranges::for_each(smd::cl::conformance::macro_functions,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - MacroIntegration") {
    std::ranges::for_each(smd::cl::conformance::macro_integration,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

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

TEST_CASE("CorpusTest - NonlocalControl") {
    std::ranges::for_each(smd::cl::conformance::nonlocal_control,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - MultipleValues") {
    std::ranges::for_each(smd::cl::conformance::multiple_values,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - Conditions") {
    std::ranges::for_each(smd::cl::conformance::conditions, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(runs_as_expected(c));
    });
}

TEST_CASE("CorpusTest - Restarts") {
    std::ranges::for_each(smd::cl::conformance::restarts, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(runs_as_expected(c));
    });
}

TEST_CASE("CorpusTest - ListSequences") {
    std::ranges::for_each(smd::cl::conformance::list_sequences,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - ListLibrary") {
    std::ranges::for_each(smd::cl::conformance::list_library,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - CharactersAndStrings") {
    std::ranges::for_each(smd::cl::conformance::characters_and_strings,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - StringSequences") {
    std::ranges::for_each(smd::cl::conformance::string_sequences,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - Vectors") {
    std::ranges::for_each(smd::cl::conformance::vectors, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(runs_as_expected(c));
    });
}

TEST_CASE("CorpusTest - Places") {
    std::ranges::for_each(smd::cl::conformance::places, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(runs_as_expected(c));
    });
}

TEST_CASE("CorpusTest - PlaceMacros") {
    std::ranges::for_each(smd::cl::conformance::place_macros,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - DestructiveSequences") {
    std::ranges::for_each(smd::cl::conformance::destructive_sequences,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - IntegerArithmetic") {
    std::ranges::for_each(smd::cl::conformance::integer_arithmetic,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - Bignums") {
    std::ranges::for_each(smd::cl::conformance::bignums, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(runs_as_expected(c));
    });
}

TEST_CASE("CorpusTest - Ratios") {
    std::ranges::for_each(smd::cl::conformance::ratios, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(runs_as_expected(c));
    });
}

TEST_CASE("CorpusTest - IntegerFunctions") {
    std::ranges::for_each(smd::cl::conformance::integer_functions,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - Floats") {
    std::ranges::for_each(smd::cl::conformance::floats, [](auto const &c) {
        INFO(c.name);
        INFO(c.source);
        CHECK(runs_as_expected(c));
    });
}

TEST_CASE("CorpusTest - ValuePrinter") {
    std::ranges::for_each(smd::cl::conformance::value_printer,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - FloatFunctions") {
    std::ranges::for_each(smd::cl::conformance::float_functions,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - MapAndCoerce") {
    std::ranges::for_each(smd::cl::conformance::map_and_coerce,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(runs_as_expected(c));
                          });
}

TEST_CASE("CorpusTest - StringStreams") {
    std::ranges::for_each(smd::cl::conformance::string_streams,
                          [](auto const &c) {
                              INFO(c.name);
                              INFO(c.source);
                              CHECK(satisfies(c));
                          });
}
