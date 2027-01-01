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

// A builtin is an ordinary definition, so a program may replace it. Every
// program starts from its own copy of the installed table, so the program
// after it finds the builtin as it was installed.
constexpr auto replacing_a_builtin_stays_in_its_program() -> bool {
    auto const replaced = yields("(defun car (x) 42) (car 7)", 42);
    auto const untouched = yields("(car (cons 1 2))", 1);
    return replaced && untouched;
}

} // namespace

static_assert(one_form_is_its_own_value());
static_assert(two_forms_share_one_arena());
static_assert(three_forms_share_one_arena());
static_assert(an_empty_source_is_diagnosed());
static_assert(a_read_failure_and_a_run_failure_both_land_in_outcome());
static_assert(the_witness_reports_whether_it_was_defined());
static_assert(known_resolves_nil_and_t());
static_assert(replacing_a_builtin_stays_in_its_program());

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

TEST_CASE("DriverTest - ProgramsDoNotShareATable") {
    CHECK(replacing_a_builtin_stays_in_its_program());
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

static_assert(a_program_completes_with_all_its_values());

TEST_CASE("DriverTest - MultipleValues") {
    CHECK(a_program_completes_with_all_its_values());
}
