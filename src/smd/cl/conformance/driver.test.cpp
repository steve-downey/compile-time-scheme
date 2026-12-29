// src/smd/cl/conformance/driver.test.cpp                          -*-C++-*-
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

namespace {

constexpr auto yields(std::string_view source, int expected) -> bool {
    auto const done = evaluate_program(source).how;
    return done.is_value() &&
           done.as_value() == smd::cl::eval::value{value_fixnum{expected}};
}

// ------------------------------------------------------------------
// The unfold: any number of top-level forms, one arena
// ------------------------------------------------------------------

constexpr auto one_form_is_its_own_value() -> bool {
    return yields("(+ 1 2)", 3);
}

// Two forms share one arena, exactly as `machine.test.cpp`'s
// `evaluate_both` established by hand for the recursive-defun witness;
// this is the same fact through the general driver.
constexpr auto two_forms_share_one_arena() -> bool {
    return yields("(defun sq (x) (* x x)) (sq 5)", 25);
}

// More than two forms still share one arena, which `evaluate_both` could
// not exercise at all: it only ever wrapped exactly two.
constexpr auto three_forms_share_one_arena() -> bool {
    return yields("(defun a () 1) (defun b () (+ (a) 1)) (b)", 2);
}

// A program's last form may complete with several values. The limit on
// them is diagnosed rather than truncated.
constexpr auto a_program_completes_with_all_its_values() -> bool {
    auto const done = evaluate_program("(values 1 2)").how;
    auto const over =
        evaluate_program("(defun four () (values 1 1 1 1)) "
                         "(multiple-value-call #'values (four) (four) (four) "
                         "(four) (four) 1)")
            .how;
    return done.is_value() && done.as_values().all().size() == 2 &&
           over.is_error() &&
           std::string_view{over.as_error().message} == "too many values";
}

constexpr auto an_empty_source_is_diagnosed() -> bool {
    return evaluate_program("").how.is_error() &&
           evaluate_program("   ; only a comment\n").how.is_error();
}

constexpr auto a_read_failure_and_a_run_failure_both_land_in_outcome() -> bool {
    return evaluate_program("(1 2").how.is_error() &&  // unterminated
           evaluate_program("(car 2)").how.is_error(); // runs, then fails
}

// ------------------------------------------------------------------
// The witness: generalizing `machine.test.cpp`'s cleanup probe
// ------------------------------------------------------------------

constexpr auto the_witness_reports_whether_it_was_defined() -> bool {
    auto const ran =
        evaluate_program("(unwind-protect 1 (defun ran () 1))", "RAN");
    auto const not_ran = evaluate_program("1", "RAN");
    auto const ignored = evaluate_program("1"); // no witness name: false
    return ran.witness_defined && !not_ran.witness_defined &&
           !ignored.witness_defined;
}

constexpr auto known_resolves_nil_and_t() -> bool {
    auto const done = evaluate_program("nil");
    return done.how.is_value() &&
           done.how.as_value() == smd::cl::eval::symbol_value(done.known.nil);
}

} // namespace

static_assert(one_form_is_its_own_value());
static_assert(two_forms_share_one_arena());
static_assert(three_forms_share_one_arena());
static_assert(an_empty_source_is_diagnosed());
static_assert(a_read_failure_and_a_run_failure_both_land_in_outcome());
static_assert(the_witness_reports_whether_it_was_defined());
static_assert(known_resolves_nil_and_t());

TEST_CASE("DriverTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("DriverTest - OneShotChain") {
    CHECK(one_form_is_its_own_value());
    CHECK(two_forms_share_one_arena());
    CHECK(three_forms_share_one_arena());
}

TEST_CASE("DriverTest - EmptyAndFailingSources") {
    CHECK(an_empty_source_is_diagnosed());
    CHECK(a_read_failure_and_a_run_failure_both_land_in_outcome());
}

TEST_CASE("DriverTest - Witness") {
    CHECK(the_witness_reports_whether_it_was_defined());
    CHECK(known_resolves_nil_and_t());
}

namespace {
constexpr auto returned_closures_own_their_storage() -> bool {
    auto report = evaluate_program("((lambda (x) (lambda () x)) 17)");
    if (!report.how.is_value()) {
        return false;
    }
    auto const *function =
        std::get_if<smd::cl::eval::value_function>(&report.how.as_value());
    if (function == nullptr) {
        return false;
    }
    auto const *ref =
        std::get_if<smd::cl::eval::closure_ref>(&function->target);
    if (ref == nullptr) {
        return false;
    }
    // Copy the complete owner, then discard all its original storage.
    auto const handle = *ref;
    auto const copy = report;
    report = {};
    auto const &closure = copy.store.closure_at(handle);
    auto const x = copy.symbols.find("X");
    auto const bound =
        x ? smd::cl::eval::environment::lookup(copy.store, closure.env, *x)
          : std::optional<smd::cl::eval::value>{};
    return bound && *bound == smd::cl::eval::value{value_fixnum{17}} &&
           std::holds_alternative<smd::cl::core::core_lambda>(
               copy.program.branch(closure.lambda_node).tag);
}

template <smd::cl::eval::limits Limits>
constexpr auto error_is(std::string_view source, std::string_view message)
    -> bool {
    auto const report = evaluate_program<Limits>(source);
    return report.how.is_error() && report.how.as_error().message == message;
}

constexpr auto indirect_calls_obey_machine_limits() -> bool {
    using smd::cl::eval::limits;
    return error_is<limits{.closures = 0}>("(lambda () 1)",
                                           "too many closures") &&
           error_is<limits{.cells = 0}>("((lambda (x) x) 1)", "heap is full") &&
           error_is<limits{.frames = 0}>("((lambda () 1))",
                                         "control stack overflow") &&
           error_is<limits{.call_args = 2}>("(apply #'+ '(1 2 3))",
                                            "too many arguments in one call") &&
           error_is<limits{.steps = 50}>("(funcall (lambda (f) (funcall f f)) "
                                         "(lambda (f) (funcall f f)))",
                                         "evaluation step limit exceeded");
}
} // namespace
static_assert(returned_closures_own_their_storage());
static_assert(indirect_calls_obey_machine_limits());

TEST_CASE("DriverTest - ReturnedClosuresOwnTheirStorage") {
    CHECK(returned_closures_own_their_storage());
}

TEST_CASE("DriverTest - IndirectCallsObeyMachineLimits") {
    CHECK(indirect_calls_obey_machine_limits());
}

namespace {
constexpr auto parameter_binding_obeys_machine_limits() -> bool {
    using smd::cl::eval::limits;
    return error_is<limits{.cells = 0}>("((lambda (&rest xs) xs) 1)",
                                        "heap is full") &&
           error_is<limits{.cells = 0}>("((lambda (&optional x) x))",
                                        "heap is full") &&
           error_is<limits{.steps = 80}>("(defun f (&optional (x (f))) x) (f)",
                                         "evaluation step limit exceeded") &&
           error_is<limits{.frames = 8}>("(defun f (&optional (x (f))) x) (f)",
                                         "control stack overflow");
}

constexpr auto returned_rest_lists_own_their_storage() -> bool {
    auto original = evaluate_program("((lambda (&rest xs) xs) 1 2 3)");
    auto const copy = original;
    original = {};
    if (!copy.how.is_value()) {
        return false;
    }
    auto const first = smd::cl::eval::as_cons(copy.how.as_value());
    return first.valid() &&
           copy.store.cell(first).car ==
               smd::cl::eval::value{value_fixnum{1}} &&
           std::get<value_fixnum>(
               copy.store
                   .cell(smd::cl::eval::as_cons(copy.store.cell(first).cdr))
                   .car)
                   .value == 2;
}
} // namespace

static_assert(parameter_binding_obeys_machine_limits());
static_assert(returned_rest_lists_own_their_storage());
TEST_CASE("DriverTest - ParameterBindingObeysMachineLimits") {
    CHECK(parameter_binding_obeys_machine_limits());
}
TEST_CASE("DriverTest - ReturnedRestListsOwnTheirStorage") {
    CHECK(returned_rest_lists_own_their_storage());
}

namespace {
constexpr auto numbered_terms(std::string_view prefix, int count)
    -> std::string {
    return std::ranges::fold_left(std::views::iota(0, count), std::string{},
                                  [prefix](std::string text, int n) {
                                      text += ' ';
                                      text += prefix;
                                      text += static_cast<char>('0' + n / 10);
                                      text += static_cast<char>('0' + n % 10);
                                      return text;
                                  });
}

constexpr auto initialized_terms(std::string_view marker, int count)
    -> std::string {
    return std::ranges::fold_left(std::views::iota(0, count),
                                  std::string{marker},
                                  [](std::string text, int n) {
                                      text += " (p";
                                      text += static_cast<char>('0' + n / 10);
                                      text += static_cast<char>('0' + n % 10);
                                      text += ' ';
                                      text += static_cast<char>('0' + n / 10);
                                      text += static_cast<char>('0' + n % 10);
                                      text += ')';
                                      return text;
                                  });
}

constexpr auto wide_program_yields(std::string_view source, int expected)
    -> bool {
    auto const report =
        evaluate_program<smd::cl::eval::limits{}, 192, 64, 96, 64, 256, 2048>(
            source);
    return report.how.is_value() &&
           report.how.as_value() ==
               smd::cl::eval::value{value_fixnum{expected}};
}

constexpr auto fifty_required_parameters_work() -> bool {
    auto const source = "((lambda (" + numbered_terms("p", 50) +
                        ") (+ p00 p49))" + numbered_terms("", 50) + ")";
    return wide_program_yields(source, 49);
}
constexpr auto fifty_optional_parameters_work() -> bool {
    return wide_program_yields(
        "((lambda (" + initialized_terms("&optional", 50) + ") p49))", 49);
}
constexpr auto fifty_keyword_parameters_work() -> bool {
    return wide_program_yields(
        "((lambda (" + initialized_terms("&key", 50) + ") p49))", 49);
}
constexpr auto fifty_aux_parameters_work() -> bool {
    return wide_program_yields(
        "((lambda (" + initialized_terms("&aux", 50) + ") p49))", 49);
}

constexpr auto ordinary_lambda_capacity_overflows_are_diagnosed() -> bool {
    auto const too_many_parameters =
        "(lambda (" + numbered_terms("p", 65) + ") 0)";
    auto const parameters =
        evaluate_program<smd::cl::eval::limits{}, 192, 80, 96, 80, 256, 2048>(
            too_many_parameters);
    auto const too_many_arguments = "(+" + numbered_terms("", 65) + ")";
    auto const arguments =
        evaluate_program<smd::cl::eval::limits{}, 192, 80, 96, 80, 256, 2048>(
            too_many_arguments);
    return parameters.how.is_error() &&
           parameters.how.as_error().message ==
               std::string_view{"too many parameters"} &&
           arguments.how.is_error() &&
           arguments.how.as_error().message ==
               std::string_view{"too many arguments in one call"};
}

constexpr auto keyword_aux_binding_obeys_limits() -> bool {
    using smd::cl::eval::limits;
    return error_is<limits{.cells = 0}>("((lambda (&key x) x))",
                                        "heap is full") &&
           error_is<limits{.cells = 0}>("((lambda (&aux x) x))",
                                        "heap is full") &&
           error_is<limits{.frames = 8}>("(defun f (&key (x (f))) x) (f)",
                                         "control stack overflow") &&
           error_is<limits{.steps = 80}>("(defun f (&aux (x (f))) x) (f)",
                                         "evaluation step limit exceeded");
}
} // namespace

static_assert(fifty_required_parameters_work());
static_assert(fifty_optional_parameters_work());
static_assert(fifty_keyword_parameters_work());
static_assert(fifty_aux_parameters_work());
static_assert(keyword_aux_binding_obeys_limits());
static_assert(ordinary_lambda_capacity_overflows_are_diagnosed());

TEST_CASE("DriverTest - OrdinaryLambdaListsMeetAnsiMinimumParameterCounts") {
    CHECK(fifty_required_parameters_work());
    CHECK(fifty_optional_parameters_work());
    CHECK(fifty_keyword_parameters_work());
    CHECK(fifty_aux_parameters_work());
}
TEST_CASE("DriverTest - KeywordAndAuxBindingObeysLimits") {
    CHECK(keyword_aux_binding_obeys_limits());
    CHECK(ordinary_lambda_capacity_overflows_are_diagnosed());
}

namespace {
constexpr auto specials_restore_after_all_exits() -> bool {
    using smd::cl::eval::value;
    using smd::cl::eval::value_fixnum;
    auto const checked = [](std::string_view source, bool bound, int expected) {
        auto const report = evaluate_program(source);
        auto const x = report.symbols.find("C4-X");
        return report.how.is_error() && x &&
               report.symbols.value(*x).has_value() == bound &&
               (!bound ||
                *report.symbols.value(*x) == value{value_fixnum{expected}});
    };
    return checked("(defvar c4-x 1) (let ((c4-x 9)) (unwind-protect (car 2) "
                   "(setq c4-x 8)))",
                   true, 1) &&
           checked("(defvar c4-x) (let ((c4-x 9)) (unwind-protect (car 2) "
                   "(setq c4-x 8)))",
                   false, 0);
}
constexpr auto budget_exhaustion_restores_specials() -> bool {
    auto const report = evaluate_program<smd::cl::eval::limits{.steps = 80}>(
        "(defvar c4-x) (defun c4-spin () (c4-spin)) (let ((c4-x 9)) "
        "(c4-spin))");
    auto const x = report.symbols.find("C4-X");
    return report.how.is_error() && x && !report.symbols.value(*x);
}
constexpr auto later_proclamations_preserve_earlier_lexical_bindings() -> bool {
    auto const report = evaluate_program(
        "(defun c4-old (c4-x) (lambda () c4-x)) (defvar c4-x 1) "
        "(let ((f (c4-old 8))) (let ((c4-x 9)) (funcall f)))");
    return report.how.is_value() &&
           report.how.as_value() ==
               smd::cl::eval::value{smd::cl::eval::value_fixnum{8}};
}
constexpr auto top_level_progn_preserves_proclamation_order() -> bool {
    auto const report =
        evaluate_program("(progn (defvar c4-x 1) (defun c4-read () c4-x) "
                         "(let ((c4-x 9)) (c4-read)))");
    return report.how.is_value() &&
           report.how.as_value() ==
               smd::cl::eval::value{smd::cl::eval::value_fixnum{9}};
}
} // namespace
static_assert(specials_restore_after_all_exits());
static_assert(budget_exhaustion_restores_specials());
static_assert(later_proclamations_preserve_earlier_lexical_bindings());
static_assert(top_level_progn_preserves_proclamation_order());
TEST_CASE("DriverTest - SpecialRestorationAndSourceOrder") {
    CHECK(specials_restore_after_all_exits());
    CHECK(budget_exhaustion_restores_specials());
    CHECK(later_proclamations_preserve_earlier_lexical_bindings());
    CHECK(top_level_progn_preserves_proclamation_order());
}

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
    using table = smd::cl::eval::symbol_table<192, 1536>;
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
static_assert(a_program_completes_with_all_its_values());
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

TEST_CASE("DriverTest - MultipleValues") {
    CHECK(a_program_completes_with_all_its_values());
}
