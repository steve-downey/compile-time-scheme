// src/smd/cl/eval/machine.test.cpp                               -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/machine.hpp>
#include <smd/cl/eval/machine.hpp> // test 2nd include OK

#include <smd/cl/core/ast.hpp>
#include <smd/cl/elaborator/elaborate.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/result_instances.hpp>
#include <smd/cl/reader/read.hpp>

#include <catch2/catch_test_macros.hpp>

#include <ranges>
#include <string_view>
#include <variant>

using smd::cl::core::core_progn;
using smd::cl::core::core_tag;
using smd::cl::core::core_tree;
using smd::cl::elaborator::elaborate;
using smd::cl::elaborator::elaborate_into;
using smd::cl::eval::install_builtins;
using smd::cl::eval::limits;
using smd::cl::eval::machine;
using smd::cl::eval::outcome;
using smd::cl::eval::standard_symbols;
using smd::cl::eval::symbol_table;
using smd::cl::eval::value;
using smd::cl::eval::value_cons;
using smd::cl::eval::value_fixnum;
using smd::cl::eval::value_symbol;
using smd::cl::foundation::and_then;
using smd::cl::foundation::result;
using smd::cl::reader::datum_tree;
using smd::cl::reader::read;

namespace {

constexpr int datum_nodes = 96;
constexpr int datum_list = 12;
constexpr int core_nodes = 128;
constexpr int core_children = 8;

using table_type = symbol_table<256, 2048>;
using form_type = datum_tree<datum_nodes, datum_list>;
using program_type = core_tree<core_nodes, core_children>;

constexpr limits standard_limits{.cells = 256,
                                 .string_chars = 128,
                                 .closures = 8,
                                 .frames = 64,
                                 .call_args = 8,
                                 .steps = 20000};

using machine_type = machine<standard_limits, program_type, table_type>;

// ------------------------------------------------------------------
// Driving one program: install, read, elaborate, run
// ------------------------------------------------------------------

/// How a program completed, and what its symbol table looked like after —
/// the second half matters because `defun`'s only effect is on a slot.
struct report {
    outcome how;              ///< The program's completion.
    bool cleanup_ran = false; ///< Whether `RAN` acquired a definition.
};

/// Runs @p source as one top-level form.
constexpr auto evaluate(std::string_view source) -> report {
    table_type symbols;
    auto const ran = and_then(
        install_builtins(symbols), [&symbols, source](standard_symbols known) {
            return and_then(
                read<datum_nodes, datum_list>(source, symbols),
                [&symbols, known](form_type const &form) {
                    return and_then(
                        elaborate<core_nodes, core_children>(form, symbols),
                        [&symbols, known](
                            program_type const &program) -> result<outcome> {
                            machine_type running{program, symbols, known};
                            return running.run();
                        });
                });
        });
    auto const witness = symbols.find("RAN");
    bool const cleanup_ran = witness && symbols.function(*witness).has_value();
    return report{ran.has_value() ? ran.value() : outcome{ran.error()},
                  cleanup_ran};
}

constexpr auto yields(std::string_view source, int expected) -> bool {
    auto const done = evaluate(source).how;
    return done.is_value() && done.as_value() == value{value_fixnum{expected}};
}

constexpr auto is_error(std::string_view source) -> bool {
    return evaluate(source).how.is_error();
}

// ------------------------------------------------------------------
// The acceptance witness: recursive defun (DIV-0009)
// ------------------------------------------------------------------

/// Elaborates two top-level forms into one core arena and runs them in
/// order, which is what "this form, then that one" means.
///
/// One arena, because a closure names the node its body lives at: a
/// function defined by the first form is called from the second, so both
/// forms' nodes must outlive both forms.
constexpr auto evaluate_both(std::string_view first, std::string_view second)
    -> outcome {
    table_type symbols;
    program_type program;
    auto const ran =
        and_then(install_builtins(symbols), [&](standard_symbols known) {
            return and_then(
                read<datum_nodes, datum_list>(first, symbols),
                [&](form_type const &head) {
                    return and_then(
                        elaborate_into(head, symbols, program),
                        [&](int first_root) {
                            return and_then(
                                read<datum_nodes, datum_list>(second, symbols),
                                [&, first_root](form_type const &tail) {
                                    return and_then(
                                        elaborate_into(tail, symbols, program),
                                        [&, first_root](int second_root)
                                            -> result<outcome> {
                                            program_type::child_list forms;
                                            forms.push_back(first_root);
                                            forms.push_back(second_root);
                                            program.set_root(program.add_branch(
                                                core_tag{core_progn{}}, forms));
                                            machine_type running{
                                                program, symbols, known};
                                            return running.run();
                                        });
                                });
                        });
                });
        });
    return ran.has_value() ? ran.value() : outcome{ran.error()};
}

// (defun len (l) (if (null l) 0 (+ 1 (len (cdr l))))) followed by
// (len '(a b c)) is 3.
//
// It works because the callee is resolved in the function slot at the moment
// of the *call*, not captured when the definition was made: the body names
// LEN while LEN is still being defined, and finds the definition being
// installed. That is DIV-0009, and closing it is what decision D12's
// interned function slot exists for.
constexpr auto recursive_defun_counts_a_list() -> bool {
    auto const done =
        evaluate_both("(defun len (l) (if (null l) 0 (+ 1 (len (cdr l)))))",
                      "(len '(a b c))");
    return done.is_value() && done.as_value() == value{value_fixnum{3}};
}

// ------------------------------------------------------------------
// Atoms and variables
// ------------------------------------------------------------------

constexpr auto literals_evaluate_to_themselves() -> bool {
    return yields("42", 42) && yields("(progn 1 2 3)", 3) &&
           evaluate("nil").how.as_value() == evaluate("'()").how.as_value() &&
           evaluate("t").how.is_value();
}

constexpr auto an_unbound_variable_is_diagnosed() -> bool {
    return is_error("x");
}

// A quoted list is data, built by the core's own pair node rather than by
// calling whatever the function slot of CONS holds.
constexpr auto quoted_data_becomes_cons_cells() -> bool {
    auto const done = evaluate("(car '(7 8))").how;
    return done.is_value() && done.as_value() == value{value_fixnum{7}} &&
           std::holds_alternative<value_cons>(
               evaluate("'(1)").how.as_value()) &&
           std::holds_alternative<value_symbol>(evaluate("'a").how.as_value());
}

// ------------------------------------------------------------------
// Conditionals and sequences
// ------------------------------------------------------------------

// The unevaluated arm really is unevaluated: the else branch here would be
// an error if it ran.
constexpr auto if_evaluates_one_arm() -> bool {
    return yields("(if t 1 (car 2))", 1) && yields("(if nil (car 2) 3)", 3) &&
           // A two-armed if whose test is false is nil, not an error.
           evaluate("(if nil 1)").how.is_value() &&
           // Zero is true in Common Lisp; only nil is false.
           yields("(if 0 1 2)", 1);
}

constexpr auto an_error_in_a_test_stops_the_form() -> bool {
    return is_error("(if (car 2) 1 3)");
}

// ------------------------------------------------------------------
// Calls
// ------------------------------------------------------------------

constexpr auto calls_evaluate_arguments_left_to_right() -> bool {
    return yields("(+ (* 2 3) (- 10 4))", 12) && yields("(length '(1 2 3))", 3);
}

constexpr auto defun_returns_its_name() -> bool {
    auto const done = evaluate("(defun f (x) x)").how;
    return done.is_value() &&
           std::holds_alternative<value_symbol>(done.as_value());
}

constexpr auto a_defined_function_is_callable() -> bool {
    return yields("(progn (defun twice (x) (+ x x)) (twice 21))", 42) &&
           // The body is an implicit progn, and the parameters are lexical.
           yields("(progn (defun f (a b) (progn 0 (+ a b))) (f 1 2))", 3);
}

// A builtin is not a special case in the call path: it is a symbol whose
// function slot happens to hold one, so redefining it works like anything
// else (decision D12).
constexpr auto a_builtin_can_be_redefined() -> bool {
    return yields("(progn (defun car (x) 99) (car '(1 2)))", 99);
}

constexpr auto calling_an_undefined_function_is_diagnosed() -> bool {
    return is_error("(nosuchfunction 1)");
}

constexpr auto wrong_argument_count_is_diagnosed() -> bool {
    return is_error("(progn (defun f (x) x) (f 1 2))") &&
           is_error("(progn (defun f (x) x) (f))");
}

// A parameter shadows an outer binding of the same name, because the
// environment is an association list extended on the left.
constexpr auto parameters_shadow() -> bool {
    return yields("(progn (defun inner (x) x) (defun outer (x) (inner 2)) "
                  "(outer 1))",
                  2);
}

// ------------------------------------------------------------------
// The third channel: block and return-from
// ------------------------------------------------------------------

// An unwind aimed at a block lands there and becomes that block's value.
constexpr auto return_from_lands_at_its_block() -> bool {
    return yields("(block here (return-from here 5) (car 2))", 5) &&
           // A block whose body completes normally is its last form's value.
           yields("(block here 1 2)", 2) &&
           // return-from with no value carries nil.
           evaluate("(block here (return-from here))").how.is_value();
}

// Every defun body sits in a block named for the function (ANSI 3.1.2.1.2.2),
// which is what makes return-from usable without a block of one's own.
constexpr auto a_defun_body_is_a_block() -> bool {
    return yields("(progn (defun f (x) (return-from f 7) (car 2)) (f 1))", 7);
}

// An unwind with no matching block reaches the top as an unwind — not as an
// error. Decision D13's whole point: control flow does not travel in the
// error channel, so it is still recognisably control flow when it escapes.
constexpr auto an_unaimed_unwind_reaches_the_top() -> bool {
    auto const done = evaluate("(block here 1) (return-from here 1)");
    auto const escaped = evaluate("(return-from nowhere 4)").how;
    return escaped.is_unwind() && !escaped.is_error() &&
           escaped.as_unwind().payload == value{value_fixnum{4}} &&
           done.how.is_error(); // trailing input: two forms, one read
}

// An unwind passes through an intervening block that is not its target.
constexpr auto an_unwind_passes_through_a_foreign_block() -> bool {
    auto const done = evaluate("(block outer (block inner "
                               "(return-from outer 9)) (car 2))")
                          .how;
    return done.is_value() && done.as_value() == value{value_fixnum{9}};
}

// ------------------------------------------------------------------
// unwind-protect: one cleanup, three channels
// ------------------------------------------------------------------

// The property decision D13 says has to be *reconstructed* once the channels
// are split. Under a one-wire result the four outcomes are merged before
// unwind-protect sees them, so one unconditional statement suffices; here
// they are not merged, and the k_protect frame is what makes "cleanup runs
// on all three" structural. Each case checks the cleanup ran *and* that the
// protected form's own completion survived it.
constexpr auto cleanup_runs_on_the_value_channel() -> bool {
    auto const done = evaluate("(unwind-protect 1 (defun ran () 1))");
    return done.cleanup_ran && done.how.is_value() &&
           done.how.as_value() == value{value_fixnum{1}};
}

constexpr auto cleanup_runs_on_the_error_channel() -> bool {
    auto const done = evaluate("(unwind-protect (car 2) (defun ran () 1))");
    return done.cleanup_ran && done.how.is_error();
}

constexpr auto cleanup_runs_on_the_unwind_channel() -> bool {
    auto const done = evaluate(
        "(block out (unwind-protect (return-from out 6) (defun ran () 1)))");
    return done.cleanup_ran && done.how.is_value() &&
           done.how.as_value() == value{value_fixnum{6}};
}

// Several cleanups all run, in order, and none of them contributes a value.
constexpr auto every_cleanup_runs_and_none_is_the_value() -> bool {
    return yields("(unwind-protect 3 1 2)", 3);
}

// A transfer out of a cleanup replaces what it was cleaning up after: there
// is nothing left to re-emit.
constexpr auto a_transfer_out_of_a_cleanup_wins() -> bool {
    return is_error("(unwind-protect 1 (car 2))");
}

// The negative control for the three tests above: the probe answers false
// when the definition it watches for does not run, so the three "cleanup
// ran" results say something.
constexpr auto the_cleanup_probe_can_say_no() -> bool {
    return !evaluate("(if nil (defun ran () 1) 2)").cleanup_ran &&
           !evaluate("1").cleanup_ran;
}

// ------------------------------------------------------------------
// Capacity is diagnosed, never asserted
// ------------------------------------------------------------------

constexpr limits tight_steps{.cells = 32,
                             .string_chars = 8,
                             .closures = 2,
                             .frames = 16,
                             .call_args = 4,
                             .steps = 4};

// A non-terminating object program must not become a non-terminating
// translation, so the step budget is part of the contract.
constexpr auto a_spent_step_budget_is_diagnosed() -> bool {
    table_type symbols;
    auto const ran =
        and_then(install_builtins(symbols), [&symbols](standard_symbols known) {
            return and_then(
                read<datum_nodes, datum_list>("(+ 1 (+ 2 (+ 3 4)))", symbols),
                [&symbols, known](form_type const &form) {
                    return and_then(
                        elaborate<core_nodes, core_children>(form, symbols),
                        [&symbols, known](
                            program_type const &program) -> result<outcome> {
                            machine<tight_steps, program_type, table_type>
                                running{program, symbols, known};
                            return running.run();
                        });
                });
        });
    return ran.has_value() && ran.value().is_error();
}

// Recursion depth is a diagnosed capacity rather than the C++ stack, because
// no evaluation recursion is C++ recursion.
constexpr auto an_overflowing_control_stack_is_diagnosed() -> bool {
    return is_error("(progn (defun down (n) (down n)) (down 1))");
}

// The same program is fine when it terminates within the budget.
constexpr auto bounded_recursion_finishes() -> bool {
    return yields("(progn (defun down (n) (if (= n 0) 0 (down (- n 1)))) "
                  "(down 20))",
                  0);
}

} // namespace

static_assert(recursive_defun_counts_a_list());
static_assert(literals_evaluate_to_themselves());
static_assert(an_unbound_variable_is_diagnosed());
static_assert(quoted_data_becomes_cons_cells());
static_assert(if_evaluates_one_arm());
static_assert(an_error_in_a_test_stops_the_form());
static_assert(calls_evaluate_arguments_left_to_right());
static_assert(defun_returns_its_name());
static_assert(a_defined_function_is_callable());
static_assert(a_builtin_can_be_redefined());
static_assert(calling_an_undefined_function_is_diagnosed());
static_assert(wrong_argument_count_is_diagnosed());
static_assert(parameters_shadow());
static_assert(return_from_lands_at_its_block());
static_assert(a_defun_body_is_a_block());
static_assert(an_unaimed_unwind_reaches_the_top());
static_assert(an_unwind_passes_through_a_foreign_block());
static_assert(cleanup_runs_on_the_value_channel());
static_assert(cleanup_runs_on_the_error_channel());
static_assert(cleanup_runs_on_the_unwind_channel());
static_assert(every_cleanup_runs_and_none_is_the_value());
static_assert(a_transfer_out_of_a_cleanup_wins());
static_assert(the_cleanup_probe_can_say_no());
static_assert(a_spent_step_budget_is_diagnosed());
static_assert(an_overflowing_control_stack_is_diagnosed());
static_assert(bounded_recursion_finishes());

TEST_CASE("MachineTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("MachineTest - RecursiveDefun") {
    CHECK(recursive_defun_counts_a_list());
}

TEST_CASE("MachineTest - AtomsAndVariables") {
    CHECK(literals_evaluate_to_themselves());
    CHECK(an_unbound_variable_is_diagnosed());
    CHECK(quoted_data_becomes_cons_cells());
}

TEST_CASE("MachineTest - Conditionals") {
    CHECK(if_evaluates_one_arm());
    CHECK(an_error_in_a_test_stops_the_form());
}

TEST_CASE("MachineTest - Calls") {
    CHECK(calls_evaluate_arguments_left_to_right());
    CHECK(defun_returns_its_name());
    CHECK(a_defined_function_is_callable());
    CHECK(a_builtin_can_be_redefined());
    CHECK(calling_an_undefined_function_is_diagnosed());
    CHECK(wrong_argument_count_is_diagnosed());
    CHECK(parameters_shadow());
}

TEST_CASE("MachineTest - BlockAndReturnFrom") {
    CHECK(return_from_lands_at_its_block());
    CHECK(a_defun_body_is_a_block());
    CHECK(an_unaimed_unwind_reaches_the_top());
    CHECK(an_unwind_passes_through_a_foreign_block());
}

namespace {
constexpr auto a_throw_selects_by_dynamic_tag() -> bool {
    return yields("(catch 1 (+ 10 (catch 2 (throw 1 5))))", 5) &&
           yields("(+ 10 (catch 1 (catch 2 (throw 2 5)) 7))", 17) &&
           is_error("(catch 1 (throw 2 5))") && is_error("(throw 1 2)");
}

// A diagnosed throw takes the error channel, which runs cleanups on the way
// out. DIV-0011.
constexpr auto an_uncaught_throw_runs_cleanups() -> bool {
    auto const done = evaluate("(unwind-protect (throw 1 2) (defun ran () 1))");
    return done.how.is_error() && done.cleanup_ran;
}

// Each transfer reuses the tagbody's frame, so the loop's length is not
// bounded by the 256 frames the machine has.
constexpr auto a_go_loop_is_not_bounded_by_frames() -> bool {
    return yields("((lambda (n) (tagbody a (setq n (+ n 1)) (if (< n 300) "
                  "(go a))) n) 0)",
                  300);
}
} // namespace

static_assert(a_throw_selects_by_dynamic_tag());
static_assert(an_uncaught_throw_runs_cleanups());

TEST_CASE("MachineTest - CatchAndTagbody") {
    CHECK(a_throw_selects_by_dynamic_tag());
    CHECK(an_uncaught_throw_runs_cleanups());
    CHECK(a_go_loop_is_not_bounded_by_frames());
}

namespace {
// A frame that waits for a subform takes its primary value; a form's last
// subform passes on all of its values, through exits and cleanups alike.
constexpr auto values_reach_the_form_that_receives_them() -> bool {
    return yields("(+ (values 1 2) (values 3))", 4) &&
           yields("(multiple-value-call #'+ (values 1 2) (values) 3)", 6) &&
           yields("(multiple-value-call #'+ (block b (return-from b "
                  "(values 1 2)) 9))",
                  3) &&
           yields("(multiple-value-call #'+ (catch 1 (throw 1 (values 1 2))))",
                  3) &&
           yields("(multiple-value-call #'+ (unwind-protect (values 1 2) "
                  "(values 4 5 6)))",
                  3) &&
           yields("(multiple-value-call #'+ (values-list '(1 2 3)))", 6) &&
           is_error("(+ (values))") && is_error("(values-list '(1 . 2))");
}

constexpr auto a_completion_keeps_every_value() -> bool {
    auto const three = evaluate("(values 1 2 3)").how;
    auto const none = evaluate("(values)").how;
    return three.is_value() && three.as_values().all().size() == 3 &&
           three.as_value() == value{value_fixnum{1}} && none.is_value() &&
           none.as_values().all().empty();
}

// GO's payload is a statement ordinal, not a bundle of values.
constexpr auto a_go_ordinal_is_not_a_values_bundle() -> bool {
    return yields("((lambda (n) (tagbody a (setq n (+ n 1)) (if (< n 3) "
                  "(go a))) (multiple-value-call #'+ (values n 10))) 0)",
                  13);
}
} // namespace

static_assert(values_reach_the_form_that_receives_them());
static_assert(a_completion_keeps_every_value());
static_assert(a_go_ordinal_is_not_a_values_bundle());

TEST_CASE("MachineTest - MultipleValues") {
    CHECK(values_reach_the_form_that_receives_them());
    CHECK(a_completion_keeps_every_value());
    CHECK(a_go_ordinal_is_not_a_values_bundle());
}

namespace {
// A handler runs above the signal, before anything unwinds, and leaves by an
// ordinary transfer; the type-error it receives names the rejected argument.
constexpr auto a_handler_runs_at_the_point_of_signaling() -> bool {
    return yields("(catch 'k (%handler-bind (list 'type-error (lambda (c) "
                  "(throw 'k (type-error-datum c)))) (lambda () (car 5))))",
                  5);
}

// Leaving a cluster's extent restores the handler chain: a later signal with
// no cluster around it returns nil rather than reaching the old handler.
constexpr auto leaving_a_cluster_restores_the_chain() -> bool {
    return yields("(progn (%handler-bind (list 'condition (lambda (c) (throw "
                  "'k 1))) (lambda () 0)) (if (signal \"x\") 1 2))",
                  2);
}

// An error every handler declines leaves with the diagnostic the machine
// gave before conditions existed.
constexpr auto a_declined_error_keeps_its_diagnostic() -> bool {
    auto const done =
        evaluate("(%handler-bind (list 'error (lambda (c) c)) (lambda () "
                 "nowhere))")
            .how;
    return done.is_error() &&
           std::string_view{done.as_error().message} == "unbound variable";
}

// A cluster must alternate condition type names and handlers.
constexpr auto a_malformed_cluster_is_diagnosed() -> bool {
    return is_error("(%handler-bind (list 'car #'car) (lambda () 1))") &&
           is_error("(%handler-bind (list 'error) (lambda () 1))");
}
} // namespace

static_assert(a_handler_runs_at_the_point_of_signaling());
static_assert(leaving_a_cluster_restores_the_chain());
static_assert(a_declined_error_keeps_its_diagnostic());
static_assert(a_malformed_cluster_is_diagnosed());

TEST_CASE("MachineTest - Conditions") {
    CHECK(a_handler_runs_at_the_point_of_signaling());
    CHECK(leaving_a_cluster_restores_the_chain());
    CHECK(a_declined_error_keeps_its_diagnostic());
    CHECK(a_malformed_cluster_is_diagnosed());
}

namespace {
// A bound restart's function runs where INVOKE-RESTART calls it, and its
// value is INVOKE-RESTART's.
constexpr auto a_bound_restart_runs_where_invoked() -> bool {
    return yields("(%restart-bind (list 'r (lambda (x) (+ x 1))) (lambda () "
                  "(* 10 (invoke-restart 'r 4))))",
                  50);
}

// Leaving a cluster's extent hides its restarts.
constexpr auto leaving_a_restart_cluster_hides_it() -> bool {
    return yields("(progn (%restart-bind (list 'r #'car) (lambda () 0)) (if "
                  "(find-restart 'r) 1 2))",
                  2);
}

// COMPUTE-RESTARTS lists the innermost cluster first.
constexpr auto restarts_are_listed_innermost_first() -> bool {
    return yields("(%restart-bind (list 'a #'car) (lambda () (%restart-bind "
                  "(list 'b #'car) (lambda () (if (eq (restart-name (car "
                  "(compute-restarts))) 'b) 1 0)))))",
                  1);
}

// MUFFLE-WARNING and CERROR's CONTINUE exit to the operator that established
// them, which returns nil.
constexpr auto an_exit_restart_returns_nil() -> bool {
    return yields("(%handler-bind (list 'warning (lambda (c) (muffle-warning "
                  "c))) (lambda () (if (warn \"w\") 1 2)))",
                  2) &&
           yields("(%handler-bind (list 'error (lambda (c) (continue c))) "
                  "(lambda () (if (cerror \"a\" \"b\") 1 2)))",
                  2);
}

// Invoking a restart that is not visible signals a control-error.
constexpr auto a_missing_restart_signals() -> bool {
    return yields("(catch 'k (%handler-bind (list 'control-error (lambda (c) "
                  "(throw 'k 3))) (lambda () (invoke-restart 'nope))))",
                  3);
}

// A restart cluster must alternate symbols and functions.
constexpr auto a_malformed_restart_cluster_is_diagnosed() -> bool {
    return is_error("(%restart-bind (list 5 #'car) (lambda () 1))") &&
           is_error("(%restart-bind (list 'r) (lambda () 1))");
}
} // namespace

static_assert(a_bound_restart_runs_where_invoked());
static_assert(leaving_a_restart_cluster_hides_it());
static_assert(restarts_are_listed_innermost_first());
static_assert(an_exit_restart_returns_nil());
static_assert(a_missing_restart_signals());
static_assert(a_malformed_restart_cluster_is_diagnosed());

TEST_CASE("MachineTest - Restarts") {
    CHECK(a_bound_restart_runs_where_invoked());
    CHECK(leaving_a_restart_cluster_hides_it());
    CHECK(restarts_are_listed_innermost_first());
    CHECK(an_exit_restart_returns_nil());
    CHECK(a_missing_restart_signals());
    CHECK(a_malformed_restart_cluster_is_diagnosed());
}

namespace {
// EQUAL compares structure and string contents, and a long cdr chain reuses
// one frame: this list is longer than the control stack is deep.
constexpr auto equal_descends_without_recursion() -> bool {
    return yields("(if (equal (list 1 (list 2 \"s\") 3) (list 1 (list 2 "
                  "\"s\") 3)) 1 0)",
                  1) &&
           yields("(if (equal '(1 (2)) '(1 (3))) 1 0)", 0) &&
           yields("(let ((a '(1 2 3 4 5 6 7 8 9 10 11 12))) (let ((l (append "
                  "a a a a a a))) (if (equal l (copy-list l)) (length l) 0)))",
                  72);
}

// A walk's function runs on the machine: a throw out of it leaves the walk,
// and REDUCE of nothing calls its function with no arguments.
constexpr auto a_walk_calls_through_the_machine() -> bool {
    return yields("(catch 'k (mapc (lambda (x) (if (= x 2) (throw 'k 9) x)) "
                  "'(1 2 3)))",
                  9) &&
           yields("(reduce (lambda () 4) nil)", 4) &&
           yields("(length (mapcan (lambda (x) (list x x)) '(1 2 3)))", 6);
}

// A keyword a list operation does not take signals a program-error.
constexpr auto a_walk_checks_its_keywords() -> bool {
    return yields("(catch 'k (%handler-bind (list 'program-error (lambda (c) "
                  "(throw 'k 3))) (lambda () (member 1 '(1) :start 0))))",
                  3) &&
           yields("(position 1 '(1 1 1) :from-end t)", 2);
}
} // namespace

static_assert(equal_descends_without_recursion());
static_assert(a_walk_calls_through_the_machine());
static_assert(a_walk_checks_its_keywords());

TEST_CASE("MachineTest - ListWalks") {
    CHECK(equal_descends_without_recursion());
    CHECK(a_walk_calls_through_the_machine());
    CHECK(a_walk_checks_its_keywords());
}

namespace {
// A sort moves the argument's own cells, and its merges take no stack: this
// list is longer than the control stack is deep.
constexpr auto a_sort_moves_cells() -> bool {
    return yields("(let* ((x (list 2 1)) (y (cdr x)) (s (sort x #'<))) (if "
                  "(eq s y) (if (eq (cdr s) x) 1 0) 0))",
                  1) &&
           yields("(let ((a '(12 11 10 9 8 7 6 5 4 3 2 1))) (let ((l (sort "
                  "(append a a a a a a) #'<))) (if (= (car l) 1) (if (= (car "
                  "(last l)) 12) (length l) 0) 0)))",
                  72);
}

// A set operation looks for each element with a MEMBER walk, so a throw
// out of its test leaves both walks.
constexpr auto a_set_operation_calls_through_the_machine() -> bool {
    return yields("(catch 'k (union '(1) '(2) :test (lambda (a b) (throw 'k "
                  "5))))",
                  5) &&
           yields("(length (intersection '(1 2 3) '(3 1)))", 2);
}

// SUBST never looks inside a subtree that matched: the key runs for the
// root, the match, the cdr, its car and the final nil.
constexpr auto subst_skips_a_match() -> bool {
    return yields("(let ((n 0)) (subst 'x '(1 2) '((1 2) 3) :test #'equal "
                  ":key (lambda (s) (setq n (+ n 1)) s)) n)",
                  5);
}

// REMOVE with a :count from the end drops the last matches.
constexpr auto a_count_limits_what_is_removed() -> bool {
    return yields("(length (remove 1 '(1 2 1 3 1) :count 2 :from-end t))", 3) &&
           yields("(car (remove 1 '(1 2 1 3 1) :count 2 :from-end t))", 1);
}
} // namespace

static_assert(a_sort_moves_cells());
static_assert(a_set_operation_calls_through_the_machine());
static_assert(subst_skips_a_match());
static_assert(a_count_limits_what_is_removed());

namespace {
// STRING= and its relatives read string designators and keyword bounds on
// the machine, which knows a symbol's name; a true comparison other than
// equality returns an index into the first string.
constexpr auto strings_compare_on_the_machine() -> bool {
    return yields("(if (string= 'abc \"xABCx\" :start2 1 :end2 4) 1 0)", 1) &&
           yields("(string< \"xxabc\" \"abe\" :start1 2)", 4) &&
           yields("(string-not-equal \"abc\" \"ABE\")", 2) &&
           yields("(length (string-capitalize \"ab cd\" :start 3))", 5) &&
           yields("(char-code (char (string-upcase \"abc\" :end 2) 1))", 66) &&
           yields("(char-code (char (make-string 2 :initial-element #\\z) 1))",
                  122);
}

// A walk visits a string by position as it does a list, and REMOVE of a
// string makes a string of what it keeps.
constexpr auto a_walk_visits_a_string() -> bool {
    return yields("(position #\\a \"banana\" :from-end t)", 5) &&
           yields("(count-if #'upper-case-p \"aBcD\")", 2) &&
           yields("(length (remove #\\a \"banana\" :count 2))", 4) &&
           yields("(if (stringp (delete #\\a \"aa\")) 1 0)", 1) &&
           yields("(reduce #'+ \"ab\" :key #'char-code)", 195) &&
           yields("(if (every #'char= \"ab\" \"abc\") 1 0)", 1);
}

// SEARCH and MISMATCH call their key and test as a walk does, on lists and
// strings alike.
constexpr auto a_match_compares_two_sequences() -> bool {
    return yields("(search \"ab\" \"xabab\" :from-end t)", 3) &&
           yields("(search '(2) '(1 2 3) :test #'=)", 1) &&
           yields("(search \"\" \"abc\" :start2 1)", 1) &&
           yields("(mismatch \"abcd\" '(#\\a #\\b))", 2) &&
           yields("(mismatch \"xbc\" \"abc\" :from-end t)", 1) &&
           yields("(mismatch '((1) (2)) '((1) (3)) :key #'car)", 1);
}

// CONCATENATE joins lists and strings, and the trims take a bag of either.
constexpr auto sequences_join_and_trim() -> bool {
    return yields("(length (concatenate 'list \"ab\" '(1)))", 3) &&
           yields("(if (string= (concatenate 'string \"a\" '(#\\b)) "
                  "\"ab\") 1 0)",
                  1) &&
           yields("(length (string-trim '(#\\x) \"xaxx\"))", 1) &&
           yields("(length (string-left-trim \"x\" \"xax\"))", 2);
}

// A vector literal evaluates to a fresh vector of its unevaluated elements,
// and a walk visits a vector as it does a list.
constexpr auto a_walk_visits_a_vector() -> bool {
    return yields("(svref #(1 x 3) 2)", 3) &&
           yields("(if (eq (svref #(x) 0) 'x) 1 0)", 1) &&
           yields("(if (eq #() #()) 0 1)", 1) &&
           yields("(position 3 #(1 2 3 3) :from-end t)", 3) &&
           yields("(length (remove 1 (vector 1 2 1) :count 1))", 2) &&
           yields("(if (simple-vector-p (delete 1 (vector 1))) 1 0)", 1) &&
           yields("(reduce #'+ #((1) (2)) :key #'car)", 3) &&
           yields("(search #(2) '(1 2))", 1);
}

// MAKE-ARRAY of one dimension fills a vector from its keywords, and
// CONCATENATE makes a vector.
constexpr auto make_array_fills_a_vector() -> bool {
    return yields("(svref (make-array '(2) :initial-element 4) 1)", 4) &&
           yields("(char-code (svref (make-array 2 :initial-contents "
                  "\"ab\") 1))",
                  98) &&
           yields("(svref (make-array 1 :initial-contents #(7)) 0)", 7) &&
           is_error("(make-array '(1 1))") &&
           is_error("(make-array 1 :element-type t)") &&
           yields("(length (concatenate 'simple-vector '(1) #(2) \"c\"))", 3);
}

// Storing into a literal is undefined in ANSI (CLHS 3.7.1); here it is
// allowed, and changes only the object that evaluation made, since a
// string or vector literal is made fresh each time it is evaluated
// (DIV-0044).
constexpr auto a_store_into_a_literal_changes_one_object() -> bool {
    return yields("(let ((f (lambda () \"ab\"))) (%set-char (funcall f) 0 "
                  "#\\z) (char-code (char (funcall f) 0)))",
                  97) &&
           yields("(let ((s \"ab\")) (%set-char s 0 #\\z) (char-code (char s "
                  "0)))",
                  122) &&
           yields("(let ((f (lambda () #(1)))) (%set-svref (funcall f) 0 5) "
                  "(svref (funcall f) 0))",
                  1);
}

// SORT and NREVERSE of a string or a vector change that object and return
// it, which ANSI allows and does not require, so these are pinned here and
// not in the corpus checked against SBCL. The predicate sees the vector
// whole while the sort runs, because the sort works on a copy of its list.
constexpr auto sequences_change_in_place() -> bool {
    return yields("(let ((v (vector 3 1 2))) (sort v #'<) "
                  "(+ (* 100 (svref v 0)) (* 10 (svref v 1)) (svref v 2)))",
                  123) &&
           yields("(let ((s (copy-seq \"cab\"))) "
                  "(if (eq s (sort s #'char<)) (char-code (char s 0)) 0))",
                  97) &&
           yields("(let ((v (vector 3 1 2))) (if (eq v (stable-sort v #'<)) "
                  "(svref v 2) 0))",
                  3) &&
           yields("(let ((v (vector 3 1 2))) "
                  "(sort v (lambda (a b) (svref v 2) (< a b))) (length v))",
                  3) &&
           yields("(let ((v (vector 1 2 3))) (if (eq v (nreverse v)) "
                  "(svref v 0) 0))",
                  3) &&
           yields("(let ((s (copy-seq \"ab\"))) (if (eq s (nreverse s)) "
                  "(char-code (char s 0)) 0))",
                  98) &&
           yields("(let ((v (vector 1 2 1))) (if (eq v (delete 1 v)) 0 "
                  "(length v)))",
                  3);
}

// FILL and REPLACE of a vector store into its own list of elements, so a
// copy made before is unchanged; REPLACE of a list into itself, to later
// positions, moves each element before it is overwritten.
constexpr auto stores_reach_the_sequence() -> bool {
    return yields("(let* ((v (vector 1 2 3)) (w (copy-seq v))) (fill v 0) "
                  "(+ (svref w 0) (svref w 1) (svref w 2)))",
                  6) &&
           yields("(let ((l (list 1 2 3 4))) (replace l l :start1 2) "
                  "(+ (* 1000 (first l)) (* 100 (second l)) "
                  "(* 10 (third l)) (fourth l)))",
                  1212) &&
           yields("(let ((v (vector 1 2 3 4))) (replace v v :start1 1) "
                  "(+ (* 1000 (svref v 0)) (* 100 (svref v 1)) "
                  "(* 10 (svref v 2)) (svref v 3)))",
                  1123) &&
           is_error("(fill (cons 1 2) 0)") &&
           is_error("(replace (list 1) (cons 1 2))");
}
} // namespace

static_assert(sequences_change_in_place());
static_assert(stores_reach_the_sequence());
static_assert(a_store_into_a_literal_changes_one_object());
static_assert(strings_compare_on_the_machine());
static_assert(a_walk_visits_a_vector());
static_assert(make_array_fills_a_vector());
static_assert(a_walk_visits_a_string());
static_assert(a_match_compares_two_sequences());
static_assert(sequences_join_and_trim());

TEST_CASE("MachineTest - CharactersAndStrings") {
    CHECK(strings_compare_on_the_machine());
}

TEST_CASE("MachineTest - StringsAreSequences") {
    CHECK(a_walk_visits_a_string());
    CHECK(a_match_compares_two_sequences());
    CHECK(sequences_join_and_trim());
}

TEST_CASE("MachineTest - Stores") {
    CHECK(a_store_into_a_literal_changes_one_object());
}

TEST_CASE("MachineTest - Vectors") {
    CHECK(a_walk_visits_a_vector());
    CHECK(make_array_fills_a_vector());
}

TEST_CASE("MachineTest - DestructiveSequences") {
    CHECK(sequences_change_in_place());
    CHECK(stores_reach_the_sequence());
}

TEST_CASE("MachineTest - ListLibrary") {
    CHECK(a_sort_moves_cells());
    CHECK(a_set_operation_calls_through_the_machine());
    CHECK(subst_skips_a_match());
    CHECK(a_count_limits_what_is_removed());
}

TEST_CASE("MachineTest - UnwindProtectOnAllThreeChannels") {
    CHECK(cleanup_runs_on_the_value_channel());
    CHECK(cleanup_runs_on_the_error_channel());
    CHECK(cleanup_runs_on_the_unwind_channel());
    CHECK(every_cleanup_runs_and_none_is_the_value());
    CHECK(a_transfer_out_of_a_cleanup_wins());
    CHECK(the_cleanup_probe_can_say_no());
}

TEST_CASE("MachineTest - CapacityIsDiagnosed") {
    CHECK(a_spent_step_budget_is_diagnosed());
    CHECK(an_overflowing_control_stack_is_diagnosed());
    CHECK(bounded_recursion_finishes());
}

namespace {
constexpr auto a_later_invocation_sees_restored_special(std::string_view first,
                                                        bool initially_bound)
    -> bool {
    table_type symbols;
    auto const installed = install_builtins(symbols);
    if (!installed.has_value()) {
        return false;
    }
    auto const x = symbols.intern("C4-X");
    symbols.proclaim_special(x);
    if (initially_bound) {
        symbols.set_value(x, value{value_fixnum{3}});
    }
    program_type program;
    auto const a = and_then(read<datum_nodes, datum_list>(first, symbols),
                            [&](form_type const &form) {
                                return elaborate_into(form, symbols, program);
                            });
    auto const b =
        and_then(read<datum_nodes, datum_list>("((lambda () c4-x))", symbols),
                 [&](form_type const &form) {
                     return elaborate_into(form, symbols, program);
                 });
    if (!a.has_value() || !b.has_value()) {
        return false;
    }
    constexpr limits bounded{.steps = 80};
    machine<bounded, program_type, table_type> running{program, symbols,
                                                       installed.value()};
    auto const failed = running.run(a.value());
    auto const fresh = running.run(b.value());
    return failed.is_error() &&
           (initially_bound
                ? fresh.is_value() && fresh.as_value() == value{value_fixnum{3}}
                : fresh.is_error());
}
constexpr auto dynamic_bindings_do_not_survive_a_failed_invocation() -> bool {
    return a_later_invocation_sees_restored_special(
               "(let ((c4-x 9)) (unwind-protect (car 2) (setq c4-x 8)))",
               true) &&
           a_later_invocation_sees_restored_special(
               "(let ((c4-x 9)) (unwind-protect (car 2) (setq c4-x 8)))",
               false) &&
           a_later_invocation_sees_restored_special(
               "(let ((c4-x 9)) (funcall (lambda (f) (funcall f f)) (lambda "
               "(f) (funcall f f))))",
               true) &&
           a_later_invocation_sees_restored_special(
               "(let ((c4-x 9)) (funcall (lambda (f) (funcall f f)) (lambda "
               "(f) (funcall f f))))",
               false);
}
} // namespace
static_assert(dynamic_bindings_do_not_survive_a_failed_invocation());
TEST_CASE("MachineTest - DynamicRestorationBeforeFreshInvocation") {
    CHECK(dynamic_bindings_do_not_survive_a_failed_invocation());
}

namespace {
// The machine runs no macro expander, so these tests establish their handlers
// with the %HANDLER-BIND builtin and leave by THROW, as HANDLER-CASE would.

// A quotient that is a ratio signals an ARITHMETIC-ERROR, whose operation
// and operands name the call, until ratios exist (DIV-0046).
constexpr auto a_ratio_quotient_signals() -> bool {
    return yields("(catch 'k (%handler-bind (list 'arithmetic-error (lambda "
                  "(c) (throw 'k (length (arithmetic-error-operands c))))) "
                  "(lambda () (/ 1 2))))",
                  2) &&
           yields("(catch 'k (%handler-bind (list 'arithmetic-error (lambda "
                  "(c) (throw 'k (if (eq (arithmetic-error-operation c) '/) "
                  "7 0)))) (lambda () (/ 7 2))))",
                  7) &&
           yields("(catch 'k (%handler-bind (list 'division-by-zero (lambda "
                  "(c) (throw 'k 1)) 'arithmetic-error (lambda (c) (throw 'k "
                  "7))) (lambda () (/ 1 2))))",
                  7);
}

// An integer has no size limit: a result outside the fixnum range is a
// bignum, a bignum literal evaluates to one, quoted or not, and a result back
// inside the range is a fixnum again.
constexpr auto integers_have_no_size_limit() -> bool {
    return yields("(- (+ 2147483647 1) 1)", 2147483647) &&
           yields("(if (= (* 65536 65536) 4294967296) 7 0)", 7) &&
           yields("(if (eql (* 4294967296 4294967296) "
                  "18446744073709551616) 7 0)",
                  7) &&
           yields("(if (eql '#x100000000 4294967296) 7 0)", 7) &&
           yields("(floor 4294967296 3)", 1431655765) &&
           yields("(if (typep (1+ most-positive-fixnum) 'bignum) 7 0)", 7) &&
           yields("(if (typep 4294967296 'fixnum) 0 7)", 7) &&
           yields("(+ most-positive-fixnum most-negative-fixnum)", -1) &&
           yields("(if (= (- most-negative-fixnum) 2147483648) 7 0)", 7);
}

// A zero divisor signals DIVISION-BY-ZERO even when the dividend is zero, as
// ANSI says; SBCL returns 0 for (/ 0 0).
constexpr auto zero_by_zero_signals() -> bool {
    return yields("(catch 'k (%handler-bind (list 'division-by-zero (lambda "
                  "(c) (throw 'k 7))) (lambda () (/ 0 0))))",
                  7);
}

// TYPEP answers the numeric type names, and a numeric name is not a
// condition type.
constexpr auto typep_knows_the_numeric_types() -> bool {
    return yields("(if (typep 3 'fixnum) 7 0)", 7) &&
           yields("(if (typep 'a 'integer) 0 7)", 7) &&
           yields("(if (typep (make-condition 'error) 'number) 0 7)", 7);
}
} // namespace

static_assert(a_ratio_quotient_signals());
static_assert(integers_have_no_size_limit());
static_assert(zero_by_zero_signals());
static_assert(typep_knows_the_numeric_types());

TEST_CASE("MachineTest - IntegerArithmetic") {
    CHECK(a_ratio_quotient_signals());
    CHECK(integers_have_no_size_limit());
    CHECK(zero_by_zero_signals());
    CHECK(typep_knows_the_numeric_types());
}
