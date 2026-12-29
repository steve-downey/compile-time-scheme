// src/smd/cl/conformance/driver_macros.test.cpp                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/conformance/driver.hpp> // test 2nd include OK

#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/environment.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/machine.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <variant>

using smd::cl::conformance::evaluate_program;
using smd::cl::eval::value_fixnum;
using smd::cl::eval::value_symbol;

// Macro functions. Constant evaluation keeps what each check allocates
// until the end of the file, so the driver's checks are split across four
// files, and no one of them needs as much memory to compile.

namespace {

constexpr auto yields(std::string_view source, int expected) -> bool {
    auto const done = evaluate_program(source).how;
    return done.is_value() &&
           done.as_value() == smd::cl::eval::value{value_fixnum{expected}};
}

} // namespace

// ------------------------------------------------------------------
// Macro functions: expansion limits, owned results and scope decisions
// ------------------------------------------------------------------

namespace {
template <smd::cl::eval::limits Limits = smd::cl::eval::limits{}>
constexpr auto error_contains(std::string_view source, std::string_view message)
    -> bool {
    auto const report = evaluate_program<Limits>(source);
    return report.how.is_error() &&
           std::string_view{report.how.as_error().message}.contains(message);
}

// Each expansion allocates its argument cells and the closures of its
// binding chain, and the heap is never collected. A budget wide enough for
// every rewrite shows that the rewrite limit, not storage, stops a loop.
constexpr auto expansion_loops_exhaust_the_rewrite_budget() -> bool {
    using smd::cl::eval::limits;
    constexpr limits roomy{.cells = 2048, .closures = 320};
    return error_contains<roomy>("(defmacro m () '(m)) (m)",
                                 "rewrite limit exceeded") &&
           error_contains<roomy>("(defmacro m () '(m)) (+ 1 (m))",
                                 "rewrite limit exceeded");
}

constexpr std::string_view doubled =
    "(defun dup (n x) (if (= n 0) x (dup (- n 1) (list x x)))) ";

constexpr auto an_expansion_too_big_for_datum_storage_is_diagnosed() -> bool {
    // Shared heap structure becomes a tree: eight doublings need 511 nodes.
    return error_contains(std::string{doubled} +
                              "(defmacro m () (list 'quote (dup 8 1)))"
                              " (m)",
                          "macro expansion output full");
}

constexpr auto expansions_are_copied_into_checked_datum_storage() -> bool {
    return error_contains("(defun wide (n x) (if (= n 0) x (wide (- n 1) "
                          "(cons n x)))) (defmacro m () (list 'quote (wide 17 "
                          "nil))) (m)",
                          "macro expansion list too wide") &&
           yields(std::string{doubled} +
                      "(defmacro m () (list 'quote (dup 3 7))) "
                      "(car (car (car (m))))",
                  7);
}

// DIV-0037: a macro may not return an object that has no source syntax, and
// DEFMACRO is processed only as a top-level form. Both are scope decisions.
constexpr auto unsupported_macro_surfaces_are_diagnosed() -> bool {
    return error_contains("(defmacro m () (lambda () 1)) (m)",
                          "no source syntax") &&
           error_contains("(let () (defmacro m () 7))",
                          "only as a top-level form") &&
           error_contains("(defmacro m (&key ((:k (a b)))) a)",
                          "destructuring a keyword parameter");
}

// The null lexical environment is the only expansion environment.
constexpr auto the_expansion_environment_is_the_null_environment() -> bool {
    return yields("(defmacro m (&environment e) (if e 0 7)) (m)", 7);
}

constexpr auto macro_and_function_definitions_replace_each_other() -> bool {
    auto const report =
        evaluate_program("(defun f () 1) (defmacro f () 7) (f)", "F");
    return report.how.is_value() &&
           report.how.as_value() == smd::cl::eval::value{value_fixnum{7}} &&
           !report.witness_defined &&
           yields("(defmacro f () 1) (defun f () 7) (f)", 7);
}

constexpr auto top_level_expansions_are_processed_in_order() -> bool {
    return yields("(defmacro m () '(progn (defmacro n () 7) (n))) (m)", 7) &&
           yields("(progn (progn (defmacro m () 7)) (m))", 7);
}

constexpr auto elaboration_alone_runs_no_macro_definition() -> bool {
    using table = smd::cl::eval::symbol_table<384, 3072>;
    table symbols;
    smd::cl::core::core_tree<192, 8> program;
    return smd::cl::eval::install_builtins(symbols).has_value() &&
           !smd::cl::conformance::read_and_elaborate_all<128, 16>(
                "(defmacro m () 7) (m)", symbols, program)
                .has_value();
}
} // namespace
// Runtime only: 256 expansions exceed GCC's default constexpr operation
// limit. The same rewrite-limit path is constant-evaluated, at a smaller
// scale, by ExpandTest - UserMacroRewriteLimit.
// Also runtime only: copying a 511-node expansion needs about 35 million
// operations, just over GCC's default limit of 33554432 since the condition
// builtins lengthened the symbol table. The two cases beside it in
// expansions_are_copied_into_checked_datum_storage are constant-evaluated.
static_assert(expansions_are_copied_into_checked_datum_storage());
static_assert(unsupported_macro_surfaces_are_diagnosed());
static_assert(the_expansion_environment_is_the_null_environment());
static_assert(macro_and_function_definitions_replace_each_other());
static_assert(top_level_expansions_are_processed_in_order());
static_assert(elaboration_alone_runs_no_macro_definition());
TEST_CASE("DriverTest - MacroExpansionLimits") {
    CHECK(expansion_loops_exhaust_the_rewrite_budget());
    CHECK(an_expansion_too_big_for_datum_storage_is_diagnosed());
    CHECK(expansions_are_copied_into_checked_datum_storage());
}
TEST_CASE("DriverTest - MacroScopeAndTopLevelOrder") {
    CHECK(unsupported_macro_surfaces_are_diagnosed());
    CHECK(the_expansion_environment_is_the_null_environment());
    CHECK(macro_and_function_definitions_replace_each_other());
    CHECK(top_level_expansions_are_processed_in_order());
    CHECK(elaboration_alone_runs_no_macro_definition());
}
