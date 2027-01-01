// src/smd/cps/cps_corpus.test.cpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The conversion, and no encoding, on the conformance corpus. Everything here
// runs at runtime, so one translation unit takes every entry.

#include <smd/cps/convert_to_cps.hpp>
#include <smd/cps/convert_to_cps.hpp> // test 2nd include OK

#include <smd/cl/conformance/corpus.hpp>
#include <smd/cl/conformance/driver.hpp>
#include <smd/cps/check_cps.hpp>
#include <smd/cps/core_check.hpp>
#include <smd/cps/core_corpus.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_runtime.hpp>
#include <smd/cps/core_source.hpp>
#include <smd/cps/cps_form.hpp>
#include <smd/cps/evaluate_cps.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

using smd::cl::conformance::corpus_case;
using smd::cps::core_capacity;
using smd::cps::cps_continuation;
using smd::cps::cps_entry;
using smd::cps::cps_expression_kind;
using smd::cps::cps_form;
using smd::cps::cut;

namespace {

/// For each continuation, whether each other one is on every path to it from
/// the first: the usual iteration, which does not look at scopes.
auto find_dominators(cps_form const &form) -> std::vector<std::vector<bool>> {
    std::size_t const count = form.continuations.size();
    std::vector<std::vector<bool>> dominators(count,
                                              std::vector<bool>(count, true));
    dominators[0].assign(count, false);
    dominators[0][0] = true;
    bool changed = true;
    while (std::exchange(changed, false)) {
        for (std::size_t from = 0; from != count; ++from) {
            for (int const label : called_by(form.continuations[from])) {
                auto const at = static_cast<std::size_t>(label);
                for (std::size_t other = 0; other != count; ++other) {
                    if (dominators[at][other] && other != at &&
                        !dominators[from][other]) {
                        dominators[at][other] = false;
                        changed = true;
                    }
                }
            }
        }
    }
    return dominators;
}

/// Whether every use of a name is in a continuation that the one defining the
/// name dominates.
auto uses_are_dominated(cps_form const &form) -> bool {
    std::vector<std::size_t> definer(static_cast<std::size_t>(form.names));
    auto const terms_of = [&](cps_continuation const &k) {
        std::vector<int> roots =
            operand_roots(form, k.operand_end, k.operand_count);
        roots.append_range(
            form.bindings | std::views::drop(k.first_binding) |
            std::views::take(k.binding_count) |
            std::views::transform(&smd::cps::cps_binding::expression));
        return roots;
    };
    // Calls `visit` with each node in each continuation, by position.
    auto const for_each_node = [&](auto visit) {
        for (std::size_t at = 0; at != form.continuations.size(); ++at) {
            for (int const root : terms_of(form.continuations[at])) {
                int const size =
                    form.expressions[static_cast<std::size_t>(root)].size;
                for (int const index :
                     std::views::iota(root + 1 - size, root + 1)) {
                    visit(at,
                          form.expressions[static_cast<std::size_t>(index)]);
                }
            }
        }
    };
    for (std::size_t at = 0; at != form.continuations.size(); ++at) {
        auto const &k = form.continuations[at];
        for (int const name : std::views::iota(0, k.parameter_count)) {
            definer[static_cast<std::size_t>(k.first_parameter + name)] = at;
        }
        for (auto const &binding : form.bindings |
                                       std::views::drop(k.first_binding) |
                                       std::views::take(k.binding_count)) {
            definer[static_cast<std::size_t>(binding.name)] = at;
        }
    }
    for_each_node([&](std::size_t at, auto const &node) {
        if (node.kind == cps_expression_kind::bind) {
            definer[static_cast<std::size_t>(node.first)] = at;
        }
    });
    auto const dominators = find_dominators(form);
    bool dominated = true;
    for_each_node([&](std::size_t at, auto const &node) {
        if (node.kind == cps_expression_kind::name) {
            dominated =
                dominated &&
                dominators[at][definer[static_cast<std::size_t>(node.first)]];
        }
    });
    return dominated;
}

} // namespace

TEST_CASE("CpsCorpusTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CpsCorpusTest - TheCheckersAgreeOnWhatIsSupported") {
    std::ranges::for_each(
        smd::cps::corpus_tables, [](smd::cps::corpus_table const &table) {
            std::ranges::for_each(table.cases, [](corpus_case const &entry) {
                auto const program =
                    smd::cps::elaborate_source<core_capacity{}>(entry.source);
                INFO(entry.name);
                auto const problem = check_core(program);
                if (program.error) {
                    REQUIRE(problem);
                    CHECK(problem->fault == smd::cps::core_fault::unreadable);
                } else {
                    CHECK((problem ? problem->name : std::string_view{}) ==
                          first_unsupported(program));
                }
            });
        });
}

TEST_CASE("CpsCorpusTest - FormsAgreeWithTheMachine") {
    std::size_t joins = 0;
    std::size_t continuations = 0;
    std::ranges::for_each(
        smd::cps::supported_entries, [&](corpus_case const *entry) {
            INFO(entry->name);
            INFO(entry->source);
            auto const program =
                smd::cps::elaborate_source<core_capacity{}>(entry->source);
            REQUIRE_FALSE(check_core(program));
            auto const expected =
                smd::cl::conformance::evaluate_program(entry->source).how;
            for (cut const cutting : {cut::suspensions, cut::signals}) {
                auto const form = convert_to_cps(program, cutting);
                INFO(print_form(form, program.symbols));
                CHECK_FALSE(check_cps(form, cutting));
                CHECK(uses_are_dominated(form));
                // Nothing in the subset makes a continuation outlive a call.
                CHECK(std::ranges::all_of(
                    form.continuations,
                    [](cps_entry entry_mark) {
                        return entry_mark == cps_entry::direct;
                    },
                    &cps_continuation::entry));
                smd::cps::default_heap heap;
                CHECK(
                    smd::cps::same_outcome(evaluate_cps(form, heap), expected));
                if (cutting == cut::suspensions) {
                    // There is no serious term.
                    CHECK(form.continuations.size() == 1);
                }
                continuations += form.continuations.size();
                std::vector<int> calls(form.continuations.size());
                for (cps_continuation const &k : form.continuations) {
                    for (int const label : called_by(k)) {
                        ++calls[static_cast<std::size_t>(label)];
                    }
                }
                joins += static_cast<std::size_t>(std::ranges::count_if(
                    calls, [](int count) { return count > 1; }));
            }
        });
    // The corpus does exercise continuations and joins.
    CHECK(continuations > 3 * smd::cps::supported_entries.size());
    CHECK(joins > 0);
}
