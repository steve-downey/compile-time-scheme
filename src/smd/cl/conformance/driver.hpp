// src/smd/cl/conformance/driver.hpp                              -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_CONFORMANCE_DRIVER_HPP
#define SRC_SMD_CL_CONFORMANCE_DRIVER_HPP

#include <smd/cl/core/ast.hpp>
#include <smd/cl/elaborator/elaborate.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/machine.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/result_instances.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/macroexpand/expand.hpp>
#include <smd/cl/reader/cursor.hpp>
#include <smd/cl/reader/datum.hpp>
#include <smd/cl/reader/read.hpp>
#include <smd/cl/reader/readtable.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <ranges>
#include <string_view>
#include <variant>

/// The conformance driver: the fourth file of R6, and the answer to R5's
/// step brief noting that driving a program is four steps — install, read,
/// elaborate, run — with no one-shot entry point yet.
///
/// `src/smd/cl/eval/machine.test.cpp` had this chained through
/// `foundation::and_then` twice already, once for a single form and once
/// for two forms sharing one arena; a conformance corpus wants the general
/// case (a source string of *any* number of top-level forms) as a real
/// component, not copied a third time.
namespace smd::cl::conformance {

/// Default datum-tree node capacity for the convenience entry points below.
inline constexpr int default_datum_nodes = 128;

/// Minimum expansion arena capacity; wider input arenas retain their capacity.
inline constexpr int default_expansion_nodes = 256;

/// Default per-list element capacity for the convenience entry points.
inline constexpr int default_datum_list = 16;

/// Default core-tree node capacity for the convenience entry points.
inline constexpr int default_core_nodes = 192;

/// Default per-node subexpression capacity for the convenience entry points.
inline constexpr int default_core_children = 8;

/// Default symbol-table entry capacity for the convenience entry points.
inline constexpr int default_max_symbols = 96;

/// Default symbol-table name-character capacity for the convenience entry
/// points.
inline constexpr int default_max_name_chars = 768;

/// Default machine limits for the convenience entry points: generous enough
/// for a corpus case, never load-bearing for what a case is testing.
inline constexpr eval::limits default_limits{};

namespace detail {

/// Advances past whitespace and `;` line comments between top-level forms.
///
/// This is not @ref reader::detail::skip_intertoken_space — that function is
/// reader-private, and duplicating its block-comment handling here is not
/// worth it for a driver whose corpus controls its own spelling. A `#|...|#`
/// block comment between two top-level forms is simply outside what this
/// unfold recognizes; nothing in the conformance corpus needs one there.
[[nodiscard]] constexpr auto skip_between_forms(reader::cursor cur,
                                                reader::readtable const &table)
    -> reader::cursor {
    while (true) {
        while (!cur.empty() && table.is_whitespace(cur.peek())) {
            cur = cur.bump();
        }
        if (cur.empty() ||
            table.macro_of(cur.peek()) != reader::macro_kind::semicolon) {
            return cur;
        }
        while (!cur.empty() && cur.peek() != '\n') {
            cur = cur.bump();
        }
    }
}

} // namespace detail

// 74829ac7-6ad9-4158-b990-7c59ffa5b40b
/// Reads every top-level datum in @p source, interning into @p symbols and
/// expanding executable macros and elaborating each into @p program — which may
/// already hold earlier forms — and returns each form's root index, in source
/// order.
///
/// This is the sequence unfold R5's step brief left available but unwritten:
/// @ref reader::read_datum already returns the cursor positioned after the
/// datum it read, so reading "the rest" is repeating the call against that
/// cursor until only intertoken space remains. A program is one core arena
/// and not several, per @ref elaborator::elaborate_into's own contract, so
/// every root this returns shares @p program with every other.
///
/// @tparam DatumNodes  Datum-tree node capacity, shared by every top-level
///                     form read (a fresh tree per form, not accumulated).
/// @tparam DatumList   Datum-tree per-list capacity.
/// @tparam SymbolTable The symbol table instantiation.
/// @tparam CoreTree    The @ref core::core_tree instantiation being filled.
/// @return The root index of each top-level form, left to right, or the
///         leftmost failure — including "no forms to read" for a source
///         that is empty once whitespace and comments are removed.
template <int DatumNodes, int DatumList, class SymbolTable, class CoreTree>
[[nodiscard]] constexpr auto read_and_elaborate_all(std::string_view source,
                                                    SymbolTable &symbols,
                                                    CoreTree &program)
    -> foundation::result<typename CoreTree::child_list> {
    typename CoreTree::child_list roots;
    reader::cursor cur = detail::skip_between_forms(reader::cursor{source},
                                                    reader::standard_readtable);
    if (cur.empty()) {
        return foundation::parse_error{{}, "no forms to read"};
    }
    while (!cur.empty()) {
        // Read, elaborate and record one form: three steps each taking the
        // previous one's output, which is what and_then is for. The
        // capacity check belongs inside the chain rather than between two
        // ladders, because running out of room is one more way this step
        // fails and not a separate kind of event.
        auto const stepped = foundation::and_then(
            reader::read_datum<DatumNodes, DatumList>(cur, symbols),
            [&](auto const &read) -> foundation::result<reader::cursor> {
                return foundation::and_then(
                    foundation::and_then(
                        macroexpand::expand<(
                            DatumNodes < default_expansion_nodes
                                ? default_expansion_nodes
                                : DatumNodes)>(read.value, symbols),
                        [&](auto const &expanded) {
                            return elaborator::elaborate_into(expanded, symbols,
                                                              program);
                        }),
                    [&](int root) -> foundation::result<reader::cursor> {
                        if (roots.size() >= roots.capacity()) {
                            return foundation::parse_error{
                                {}, "too many top-level forms"};
                        }
                        roots.push_back(root);
                        return detail::skip_between_forms(
                            read.rest, reader::standard_readtable);
                    });
            });
        if (!stepped.has_value()) {
            return stepped.error();
        }
        cur = stepped.value();
    }
    return roots;
}
// 74829ac7-6ad9-4158-b990-7c59ffa5b40b end

namespace detail {

/// Top-level PROGN propagates top-level processing to its children.
/// scan_down identifies the frontier; index order preserves source order.
template <class DatumTree, class SymbolTable>
[[nodiscard]] constexpr auto top_level_forms(DatumTree const &form,
                                             SymbolTable const &symbols) {
    enum class role { ignore, sequence, form };
    auto const progn = symbols.find("PROGN");
    auto const is_sequence = [&](int i) {
        if (!progn || form.is_leaf(i)) {
            return false;
        }
        auto const &branch = form.branch(i);
        if (branch.tag != reader::datum_branch::list ||
            branch.children.size() < 2 || !form.is_leaf(branch.children[0])) {
            return false;
        }
        auto const *head =
            std::get_if<reader::datum_symbol>(&form.leaf(branch.children[0]));
        return head && head->id == *progn;
    };
    auto const roles = foundation::scan_down<role>(
        form, [&](DatumTree const &tree, int i, role const *parent) {
            bool const top =
                i == tree.root() || (parent && *parent == role::sequence &&
                                     tree.link(i).ordinal > 0);
            return !top             ? role::ignore
                   : is_sequence(i) ? role::sequence
                                    : role::form;
        });
    foundation::static_vector<int, DatumTree{}.capacity()> roots;
    roots.append_range(roles | std::views::enumerate |
                       std::views::filter([](auto const &entry) {
                           return std::get<1>(entry) == role::form;
                       }) |
                       std::views::transform([](auto const &entry) {
                           return static_cast<int>(std::get<0>(entry));
                       }));
    return roots;
}

/// Read/elaborate/run is a source-order unfold with one persistent machine.
/// Later proclamations cannot change binding decisions in earlier code.
template <int DatumNodes, int DatumList, class SymbolTable, class CoreTree,
          class Machine>
[[nodiscard]] constexpr auto
read_and_run_all(std::string_view source, SymbolTable &symbols,
                 CoreTree &program, Machine &running,
                 eval::standard_symbols known) -> eval::outcome {
    struct state {
        reader::cursor next;
        eval::outcome how;
        bool read_any = false;
    };
    state current{
        skip_between_forms(reader::cursor{source}, reader::standard_readtable),
        eval::outcome{eval::nil_value(known)}};
    auto const finished = foundation::trampoline(
        current, static_cast<int>(source.size()) + 1, [&](state &st) {
            if (st.next.empty() || !st.how.is_value()) {
                return foundation::step_status::done;
            }
            auto const read =
                reader::read_datum<DatumNodes, DatumList>(st.next, symbols);
            if (!read.has_value()) {
                st.how = eval::outcome{read.error()};
                return foundation::step_status::done;
            }
            st.read_any = true;
            auto const expanded =
                macroexpand::expand<(DatumNodes < default_expansion_nodes
                                         ? default_expansion_nodes
                                         : DatumNodes)>(read.value().value,
                                                        symbols);
            if (!expanded.has_value()) {
                st.how = eval::outcome{expanded.error()};
                return foundation::step_status::done;
            }
            auto form = expanded.value();
            auto const roots = top_level_forms(form, symbols);
            st.how = std::ranges::fold_left(
                roots, st.how, [&](eval::outcome previous, int index) {
                    if (!previous.is_value()) {
                        return previous;
                    }
                    form.set_root(index);
                    auto const elaborated =
                        elaborator::elaborate_into(form, symbols, program);
                    if (!elaborated.has_value()) {
                        return eval::outcome{elaborated.error()};
                    }
                    program.set_root(elaborated.value());
                    return running.run(elaborated.value());
                });
            st.next = skip_between_forms(read.value().rest,
                                         reader::standard_readtable);
            return foundation::step_status::running;
        });
    if (!finished.has_value()) {
        return eval::outcome{finished.error()};
    }
    if (!current.read_any && current.how.is_value()) {
        return eval::outcome{foundation::parse_error{{}, "no forms to read"}};
    }
    return current.how;
}

/// Returns @p roots as a single core index: the root itself when there is
/// only one, otherwise a fresh @ref core::core_progn wrapping all of them —
/// "this form, then that one" is what a program of several top-level forms
/// means, the same reading @c machine.test.cpp's `evaluate_both` gave it by
/// hand.
template <class CoreTree>
[[nodiscard]] constexpr auto
combine_roots(CoreTree &program, typename CoreTree::child_list const &roots)
    -> foundation::result<int> {
    if (roots.size() == 1) {
        return roots[0];
    }
    if (program.size() >= program.capacity()) {
        return foundation::parse_error{{}, "core tree full"};
    }
    return program.add_branch(core::core_tag{core::core_progn{}}, roots);
}

} // namespace detail

/// What one call to @ref evaluate_program found: how the program completed,
/// the resolved `NIL`/`T` ids to compare a symbol result against, and —
/// when a witness name was asked for — whether that symbol acquired a
/// function definition.
///
/// The witness field generalizes the pattern `machine.test.cpp` used to
/// observe `unwind-protect`'s cleanup running: a corpus case that wants to
/// know "did this side effect happen" cannot ask the outcome alone, because
/// a cleanup's own value is discarded by design (@c detail::k_protect keeps
/// only the protected form's outcome). Asking whether a chosen symbol's
/// function slot became defined is the same probe @c machine.test.cpp
/// reaches for, formalized so a corpus case does not hand-roll it.
/// Owns every arena referenced by its outcome, including escaping closures.
/// Copies retain valid index handles because the storage owns no interior
/// pointers.
template <eval::limits Limits = default_limits,
          int CoreNodes = default_core_nodes,
          int CoreChildren = default_core_children,
          int MaxSymbols = default_max_symbols,
          int MaxNameChars = default_max_name_chars>
struct basic_program_report {
    eval::outcome how{eval::value{}}; ///< The program's completion.
    eval::standard_symbols known{};   ///< Resolved NIL/T identities.
    bool witness_defined = false; ///< Whether the witness function was defined.
    core::core_tree<CoreNodes, CoreChildren>
        program{}; ///< Owned function bodies.
    eval::symbol_table<MaxSymbols, MaxNameChars>
        symbols{}; ///< Owned names and slots.
    eval::heap<Limits.cells, Limits.string_chars, Limits.closures>
        store{}; ///< Owned objects.
};

/// The report with the convenience driver's default capacities.
using program_report = basic_program_report<>;

// e0cc2579-ecbe-41f7-973e-5649f0ba5bc6
/// Runs @p source — one or more top-level forms — start to finish: installs
/// the builtins, then reads, expands, elaborates and runs top-level forms in
/// order. The core arena and machine heap survive across forms; the evaluation
/// step budget applies to each top-level form. Top-level PROGN propagates this
/// order.
///
/// This formalizes the chain `install_builtins` -> `read` ->
/// `elaborate` -> `machine::run` that R5 left open-coded in
/// `eval/machine.test.cpp`'s local `evaluate`/`evaluate_both` helpers,
/// generalized from "one form" and "exactly two forms" to any number, which
/// is what a conformance corpus needs — its source spellings are not bounded
/// to one or two top-level forms the way a hand-written unit test's are.
///
/// A read or elaborate failure and a run-time failure both funnel into the
/// same @ref eval::outcome, exactly as `machine.test.cpp`'s helpers already
/// did: a corpus case that expects an error should not have to know which
/// stage produced it, only that the program never reached a value.
///
/// @tparam Limits         Machine storage and step budget.
/// @tparam DatumNodes     Datum-tree node capacity.
/// @tparam DatumList      Datum-tree per-list capacity.
/// @tparam CoreNodes      Core-tree node capacity.
/// @tparam CoreChildren   Core-tree per-node subexpression capacity.
/// @tparam MaxSymbols     Symbol-table entry capacity.
/// @tparam MaxNameChars   Symbol-table name-character capacity.
/// @param  source         One or more top-level forms.
/// @param  witness_name   A symbol name to check for a function definition
///                        after the run, or empty to skip the check.
template <
    eval::limits Limits = default_limits, int DatumNodes = default_datum_nodes,
    int DatumList = default_datum_list, int CoreNodes = default_core_nodes,
    int CoreChildren = default_core_children,
    int MaxSymbols = default_max_symbols,
    int MaxNameChars = default_max_name_chars>
[[nodiscard]] constexpr auto
evaluate_program(std::string_view source, std::string_view witness_name = {})
    -> basic_program_report<Limits, CoreNodes, CoreChildren, MaxSymbols,
                            MaxNameChars> {
    using table_type = eval::symbol_table<MaxSymbols, MaxNameChars>;
    using program_type = core::core_tree<CoreNodes, CoreChildren>;

    basic_program_report<Limits, CoreNodes, CoreChildren, MaxSymbols,
                         MaxNameChars>
        report;
    auto &symbols = report.symbols;
    auto &program = report.program;
    auto &known = report.known;
    auto const ran = foundation::and_then(
        eval::install_builtins(symbols),
        [&](eval::standard_symbols k) -> foundation::result<eval::outcome> {
            known = k;
            eval::machine<Limits, program_type, table_type> running{program,
                                                                    symbols, k};
            auto const how = detail::read_and_run_all<DatumNodes, DatumList>(
                source, symbols, program, running, k);
            report.store = running.store();
            return how;
        });
    bool witness_defined = false;
    if (!witness_name.empty()) {
        if (auto const found = symbols.find(witness_name)) {
            witness_defined = symbols.function(*found).has_value();
        }
    }
    report.how = ran.has_value() ? ran.value() : eval::outcome{ran.error()};
    report.witness_defined = witness_defined;
    return report;
}
// e0cc2579-ecbe-41f7-973e-5649f0ba5bc6 end

} // namespace smd::cl::conformance

#endif
