// src/smd/cl/conformance/corpus.hpp                              -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_CONFORMANCE_CORPUS_HPP
#define SRC_SMD_CL_CONFORMANCE_CORPUS_HPP

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <array>
#include <string_view>
#include <variant>

/// The conformance corpus of decision D16: one place where a program's
/// spelling, its expected outcome, and the classification of any divergence
/// live together, run against `src/smd/cl/eval` through the
/// @ref smd::cl::conformance::evaluate_program driver.
///
/// Two provenances, tagged rather than filed apart, because the honest
/// history is one narrow subset adapted from `ansi-test` (`pfdietz/ansi-test`
/// at the pinned commit recorded in `THIRD-PARTY-LICENSES.md`) plus a
/// larger hand-derived set covering the rest of the operator surface —
/// `ansi-test` leans on strings, characters and the numeric tower (D10 puts
/// all three out of scope), so most of its files contribute nothing
/// adaptable, exactly as the plan's R6 section predicted.
///
/// Every entry states its expected outcome *by channel* — value, diagnosed
/// error, or unwind — per D16: collapsing the three back into one would
/// give back exactly what R5 spent its phase separating. Nothing here pins
/// a `defect` (`docs/divergences/README.md`): the small number of `eq`
/// entries pin DIV-0002, which is a `scope-decision` and therefore may be
/// pinned; nothing exercises `(block nil ...)` or any
/// of the other currently-diagnosed gaps as if they were correct answers.
namespace smd::cl::conformance {

/// Where a corpus entry's expected outcome came from — the whole of what
/// `may this be pinned` needs distinguishing (D16's classification lives in
/// `docs/divergences/README.md`; this is narrower: not "is the behaviour
/// intended" but "did a human derive it from the spec, or lift it from
/// `ansi-test`").
enum class provenance_kind : unsigned char {
    ansi_test_adapted, ///< Adapted from a `pfdietz/ansi-test` `deftest`.
    spec_derived       ///< Hand-derived from the ANSI specification.
};

/// The program's result is this fixnum.
struct expect_fixnum {
    int value = 0; ///< The expected integer.
};

/// The program's result is the canonical `t` or `nil` symbol.
struct expect_boolean {
    bool truthy = true; ///< `true` expects `t`, `false` expects `nil`.
};

/// The program's result is some symbol, without regard to which — used
/// where the check that matters is channel and shape, not identity (a
/// `defun`'s return value, for instance; `machine.test.cpp`'s
/// `defun_returns_its_name` makes the same choice for the same reason).
struct expect_any_symbol {};

/// The program is diagnosed: some `foundation::parse_error`, from any
/// pipeline stage.
struct expect_error {};

/// The program ends with an unwind in flight, carrying this fixnum, aimed
/// at no block the program itself catches.
struct expect_unwind_fixnum {
    int value = 0; ///< The expected payload.
};

/// One corpus entry's expected outcome, exactly one alternative per D16's
/// three channels plus the two value shapes a fixnum-and-symbol-only
/// operator surface actually produces.
using expectation =
    std::variant<expect_fixnum, expect_boolean, expect_any_symbol, expect_error,
                 expect_unwind_fixnum>;

/// One conformance case: a program, what it must do, and where the
/// expectation came from.
struct corpus_case {
    std::string_view name;      ///< A short, stable, human-readable name.
    std::string_view source;    ///< One or more top-level forms.
    expectation expect;         ///< The expected outcome, by channel.
    provenance_kind provenance; ///< Adapted, or hand-derived.
    std::string_view origin;    ///< The `ansi-test` file/deftest, or the ANSI
                                ///< section the spec-derived case encodes.
};

/// Returns true if @p report's completion is the fixnum @p e names.
[[nodiscard]] constexpr auto matches(program_report const &report,
                                     expect_fixnum e) -> bool {
    return report.how.is_value() &&
           std::holds_alternative<eval::value_fixnum>(report.how.as_value()) &&
           std::get<eval::value_fixnum>(report.how.as_value()).value == e.value;
}

/// Returns true if @p report's completion is exactly `t` or `nil`, per
/// @p e.truthy.
[[nodiscard]] constexpr auto matches(program_report const &report,
                                     expect_boolean e) -> bool {
    if (!report.how.is_value()) {
        return false;
    }
    auto const expected =
        eval::symbol_value(e.truthy ? report.known.t : report.known.nil);
    return report.how.as_value() == expected;
}

/// Returns true if @p report's completion is any symbol at all.
[[nodiscard]] constexpr auto matches(program_report const &report,
                                     expect_any_symbol) -> bool {
    return report.how.is_value() &&
           std::holds_alternative<eval::value_symbol>(report.how.as_value());
}

/// Returns true if @p report's completion is a diagnosed error.
[[nodiscard]] constexpr auto matches(program_report const &report, expect_error)
    -> bool {
    return report.how.is_error();
}

/// Returns true if @p report's completion is an unwind carrying the fixnum
/// @p e names.
[[nodiscard]] constexpr auto matches(program_report const &report,
                                     expect_unwind_fixnum e) -> bool {
    return report.how.is_unwind() &&
           std::holds_alternative<eval::value_fixnum>(
               report.how.as_unwind().payload) &&
           std::get<eval::value_fixnum>(report.how.as_unwind().payload).value ==
               e.value;
}

/// Runs @p c's source through @ref evaluate_program and checks it against
/// @p c's expectation.
[[nodiscard]] constexpr auto satisfies(corpus_case const &c) -> bool {
    auto const report = evaluate_program(c.source);
    return std::visit([&report](auto const &e) { return matches(report, e); },
                      c.expect);
}

// 6bafb7e1-11a8-48bd-b0b2-341a546df04d
/// Cases adapted from `pfdietz/ansi-test` (MIT; see
/// `THIRD-PARTY-LICENSES.md` for the copyright notice and the pinned
/// commit). Every source form here is the original `deftest`'s form,
/// unrestructured — a `deftest` body using `let`, `values`, `flet`, or any
/// other operator past this project's surface was discarded rather than
/// rewritten, per the fetch-and-adapt diligence this step was given.
///
/// What *is* adapted is how the expected result is checked: this harness
/// originally could not inspect a returned symbol's name; scalar expectations
/// remain useful even though the report now owns the symbol table, so
/// a `deftest` whose expected value is a bare symbol is wrapped in `eq` or
/// `null` against a quoted literal from the *same* source string — the same
/// symbol, interned once, in the same run. That wrapping changes nothing
/// about what CL form is under test.
inline constexpr std::array<corpus_case, 35> ansi_test_adapted{{
    // cons/cons.lsp
    {"cons.error.1", "(cons)", expect_error{},
     provenance_kind::ansi_test_adapted, "cons/cons.lsp deftest cons.error.1"},
    {"cons.error.2", "(cons 'a)", expect_error{},
     provenance_kind::ansi_test_adapted, "cons/cons.lsp deftest cons.error.2"},
    {"cons.error.3", "(cons 'a 'b 'c)", expect_error{},
     provenance_kind::ansi_test_adapted, "cons/cons.lsp deftest cons.error.3"},
    {"cons-of-symbols.car", "(eq (car (cons 'a 'b)) 'a)", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "cons/cons.lsp deftest cons-of-symbols (car half)"},
    {"cons-of-symbols.cdr", "(eq (cdr (cons 'a 'b)) 'b)", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "cons/cons.lsp deftest cons-of-symbols (cdr half)"},
    {"cons-with-nil.car", "(eq (car (cons 'a nil)) 'a)", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "cons/cons.lsp deftest cons-with-nil (car half)"},
    {"cons-with-nil.cdr", "(null (cdr (cons 'a nil)))", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "cons/cons.lsp deftest cons-with-nil (cdr half)"},
    // cons/cxr.lsp — car and cdr only; every compound accessor (caar,
    // cadr, ...) is out of the operator surface and was discarded.
    {"cxr.cons.23", "(eq (car (quote (a))) 'a)", expect_boolean{true},
     provenance_kind::ansi_test_adapted, "cons/cxr.lsp deftest cons.23"},
    // cons.24, (cdr '(a . b)) => b, is NOT adapted: it needs reader syntax
    // for the dotted-pair consing dot, which the reader does not implement
    // (D6, `docs/cl-pivot-plan.md`: "deferred until a step needs it; file a
    // divergence doc when deferring bites" — DIV-0022 is that doc).
    {"cxr.cdr.1.car", "(eq (car (cdr '(a b))) 'b)", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "cons/cxr.lsp deftest cdr.1 (car-of-cdr half)"},
    {"cxr.cdr.1.cdr", "(null (cdr (cdr '(a b))))", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "cons/cxr.lsp deftest cdr.1 (cdr-of-cdr half)"},
    // data-and-control-flow/if.lsp
    {"if.1", "(if t 1 2)", expect_fixnum{1}, provenance_kind::ansi_test_adapted,
     "data-and-control-flow/if.lsp deftest if.1"},
    {"if.2", "(if nil 1 2)", expect_fixnum{2},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/if.lsp deftest if.2"},
    {"if.4", "(null (if nil 'a))", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/if.lsp deftest if.4"},
    // data-and-control-flow/progn.lsp
    {"progn.1", "(null (progn))", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/progn.lsp deftest progn.1"},
    {"progn.2", "(eq (progn 'a) 'a)", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/progn.lsp deftest progn.2"},
    {"progn.3", "(eq (progn 'b 'a) 'a)", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/progn.lsp deftest progn.3"},
    // data-and-control-flow/block.lsp
    {"block.1", "(block foo (return-from foo 1))", expect_fixnum{1},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/block.lsp deftest block.1"},
    {"block.4",
     "(eq (block foo (block foo (return-from foo 'bad)) 'good) 'good)",
     expect_boolean{true}, provenance_kind::ansi_test_adapted,
     "data-and-control-flow/block.lsp deftest block.4"},
    {"block.8", "(null (block foo))", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/block.lsp deftest block.8"},
    // data-and-control-flow/return-from.lsp — the original's `:bad` is
    // spelled `'bad` here (a quoted symbol rather than a keyword); both are
    // self-evaluating data never reached once return-from fires, so the
    // substitution changes nothing about what is under test.
    {"return-from.1", "(null (block xyz (return-from xyz) 'bad))",
     expect_boolean{true}, provenance_kind::ansi_test_adapted,
     "data-and-control-flow/return-from.lsp deftest return-from.1"},
    // data-and-control-flow/nil.lsp
    {"nil.4", "(null (car nil))", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/nil.lsp deftest nil.4"},
    {"nil.5", "(null (cdr nil))", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/nil.lsp deftest nil.5"},
    // eqt/nil.8 pins DIV-0002 (eq and eql coincide), a `scope-decision`,
    // which D16 says a test may pin.
    {"nil.8", "(eq nil 'nil)", expect_boolean{true},
     provenance_kind::ansi_test_adapted,
     "data-and-control-flow/nil.lsp deftest nil.8"},
    // data-and-control-flow/defun.lsp — defun.1's shape (a function whose
    // body is only return-from, called after definition), renamed to avoid
    // colliding with any other corpus entry's function name.
    {"defun.1",
     "(defun conformance-defun-1 () (return-from conformance-defun-1 "
     "'good)) (eq (conformance-defun-1) 'good)",
     expect_boolean{true}, provenance_kind::ansi_test_adapted,
     "data-and-control-flow/defun.lsp deftest defun.1 (renamed)"},
    // numbers/plus.lsp, numbers/minus.lsp, numbers/times.lsp
    {"plus.1", "(+)", expect_fixnum{0}, provenance_kind::ansi_test_adapted,
     "numbers/plus.lsp deftest plus.1"},
    {"minus.error.1", "(-)", expect_error{}, provenance_kind::ansi_test_adapted,
     "numbers/minus.lsp deftest minus.error.1"},
    {"times.1", "(*)", expect_fixnum{1}, provenance_kind::ansi_test_adapted,
     "numbers/times.lsp deftest *.1"},
    // numbers/number-comparison.lsp — only the arity errors are usable
    // without `let`; every literal comparison test binds its operands with
    // `let` first, which is out of the operator surface and was discarded
    // rather than inlined (the equivalent facts are hand-derived below,
    // marked spec-derived rather than claimed as ansi-test's own forms).
    {"=.error.1", "(=)", expect_error{}, provenance_kind::ansi_test_adapted,
     "numbers/number-comparison.lsp deftest =.error.1"},
    {"<.error.1", "(<)", expect_error{}, provenance_kind::ansi_test_adapted,
     "numbers/number-comparison.lsp deftest <.error.1"},
    {">.error.1", "(>)", expect_error{}, provenance_kind::ansi_test_adapted,
     "numbers/number-comparison.lsp deftest >.error.1"},
    // sequences/length.lsp
    {"length.list.1", "(length nil)", expect_fixnum{0},
     provenance_kind::ansi_test_adapted,
     "sequences/length.lsp deftest length.list.1"},
    {"length.list.2", "(length '(a b c d e))", expect_fixnum{5},
     provenance_kind::ansi_test_adapted,
     "sequences/length.lsp deftest length.list.2"},
    {"length.error.6", "(length)", expect_error{},
     provenance_kind::ansi_test_adapted,
     "sequences/length.lsp deftest length.error.6"},
    {"length.error.7", "(length nil nil)", expect_error{},
     provenance_kind::ansi_test_adapted,
     "sequences/length.lsp deftest length.error.7"},
    // length.error.8's outer `(locally (length 'a) t)` is stripped to
    // `(length 'a)`: `locally` carries no declarations here, so it is inert
    // wrapper syntax around the one form actually under test, and `locally`
    // itself is not in this project's operator surface.
    {"length.error.8", "(length 'a)", expect_error{},
     provenance_kind::ansi_test_adapted,
     "sequences/length.lsp deftest length.error.8 (locally wrapper "
     "stripped)"},
}};
// 6bafb7e1-11a8-48bd-b0b2-341a546df04d end

/// Cases hand-derived from the ANSI specification, covering the operator
/// surface `ansi-test`'s directly-adaptable forms did not reach: `quote`
/// (no dedicated `ansi-test` file at all), `list`, `null`, `not`, `eq` and
/// `eql` beyond DIV-0002's single case, `atom`, `consp`, `symbolp`,
/// multi-argument arithmetic and comparison, `unwind-protect`'s three
/// channels (every `ansi-test` case uses `let`, `push`, `catch` or
/// `tagbody`), an unaimed `return-from` reaching the top as an unwind
/// (D13), and the recursive-`defun` acceptance witness (DIV-0009).
inline constexpr std::array<corpus_case, 40> spec_derived{{
    // quote — ANSI 2.4.6: 'x reads as (quote x); quote returns its argument
    // unevaluated.
    {"quote.fixnum", "(quote 5)", expect_fixnum{5},
     provenance_kind::spec_derived, "ANSI 2.4.6, 3.1.2.1.1 (quote)"},
    {"quote.list-car", "(car (quote (1 2 3)))", expect_fixnum{1},
     provenance_kind::spec_derived, "ANSI 2.4.6, 3.1.2.1.1 (quote)"},
    {"quote.shorthand", "(eq (quote a) 'a)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 2.4.6 ('x is (quote x))"},
    // list — ANSI 5.1 (function LIST)
    {"list.car", "(car (list 1 2 3))", expect_fixnum{1},
     provenance_kind::spec_derived, "ANSI 5.1 (function LIST)"},
    {"list.length", "(length (list 1 2 3))", expect_fixnum{3},
     provenance_kind::spec_derived, "ANSI 5.1 (function LIST)"},
    {"list.empty", "(null (list))", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 5.1 ((list) is nil)"},
    // null / not — ANSI 5.1, 6.1: both true of exactly nil.
    {"null.true", "(null nil)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 5.1 (function NULL)"},
    {"null.false", "(null 1)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 5.1 (function NULL)"},
    {"not.true", "(not nil)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 6.1 (function NOT)"},
    {"not.false", "(not 5)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 6.1 (function NOT)"},
    // eq / eql — ANSI 3.2, 7.1 (eq/eql, symbols always eq to themselves;
    // eql additionally defined on numbers of the same type and value).
    {"eq.same-symbol", "(eq 'a 'a)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 3.2 (symbols are eq to themselves)"},
    {"eq.different-symbols", "(eq 'a 'b)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 3.2"},
    {"eql.same-fixnum", "(eql 3 3)", expect_boolean{true},
     provenance_kind::spec_derived,
     "ANSI 3.2 (eql on numbers of the same type and value)"},
    {"eql.different-fixnum", "(eql 3 4)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 3.2"},
    // atom / consp — ANSI 3.2, 14.1: complementary except both false of
    // nothing (every object is either a cons or an atom).
    {"atom.fixnum", "(atom 1)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 3.2 (function ATOM)"},
    {"atom.cons", "(atom (cons 1 2))", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 3.2 (function ATOM)"},
    {"consp.cons", "(consp (cons 1 2))", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 3.2 (function CONSP)"},
    {"consp.fixnum", "(consp 1)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 3.2 (function CONSP)"},
    {"consp.nil", "(consp nil)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 3.2 (nil is a symbol, not a cons)"},
    // symbolp — ANSI 3.2: nil and t are ordinary symbols.
    {"symbolp.symbol", "(symbolp 'a)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 3.2 (function SYMBOLP)"},
    {"symbolp.fixnum", "(symbolp 1)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 3.2 (function SYMBOLP)"},
    {"symbolp.nil", "(symbolp nil)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 3.2 (nil is a symbol)"},
    // Multi-argument arithmetic and comparison — ANSI 12.1 (+, -, *),
    // 12.2 (numeric comparison), n-ary in every case.
    {"plus.multi", "(+ 1 2 3)", expect_fixnum{6}, provenance_kind::spec_derived,
     "ANSI 12.1.1 (function +)"},
    {"minus.binary", "(- 5 2)", expect_fixnum{3}, provenance_kind::spec_derived,
     "ANSI 12.1.1 (function -)"},
    {"minus.unary", "(- 5)", expect_fixnum{-5}, provenance_kind::spec_derived,
     "ANSI 12.1.1 (unary - negates)"},
    {"times.multi", "(* 2 3 4)", expect_fixnum{24},
     provenance_kind::spec_derived, "ANSI 12.1.1 (function *)"},
    {"less.true", "(< 0 1)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 12.2 (function <)"},
    {"less.false", "(< 1 0)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 12.2 (function <)"},
    {"greater.true", "(> 1 0)", expect_boolean{true},
     provenance_kind::spec_derived, "ANSI 12.2 (function >)"},
    {"greater.false", "(> 0 1)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 12.2 (function >)"},
    {"numeric-equal.true", "(= 1 1 1)", expect_boolean{true},
     provenance_kind::spec_derived,
     "ANSI 12.2 (= is n-ary: no adjacent pair unequal)"},
    {"numeric-equal.false", "(= 1 2)", expect_boolean{false},
     provenance_kind::spec_derived, "ANSI 12.2 (function =)"},
    // unwind-protect — ANSI 5.2, 7.8.8: the protected form's own completion
    // survives the cleanup on every channel; the only exception is a
    // transfer out of the cleanup itself, which replaces it. Every
    // `ansi-test` unwind-protect.lsp case uses `let`, `push`, `catch` or
    // `tagbody`, none of them adaptable, so this whole group is
    // spec-derived.
    {"unwind-protect.value", "(unwind-protect 1 2 3)", expect_fixnum{1},
     provenance_kind::spec_derived,
     "ANSI 7.8.8 (cleanup forms' values are discarded)"},
    {"unwind-protect.error-propagates", "(unwind-protect (car 2) 1)",
     expect_error{}, provenance_kind::spec_derived,
     "ANSI 7.8.8 (the protected form's error is not masked)"},
    {"unwind-protect.unwind-becomes-value",
     "(block out (unwind-protect (return-from out 6) 1))", expect_fixnum{6},
     provenance_kind::spec_derived,
     "ANSI 7.8.8 and 5.2 (a caught unwind is the protected form's value)"},
    {"unwind-protect.cleanup-transfer-wins", "(unwind-protect 1 (car 2))",
     expect_error{}, provenance_kind::spec_derived,
     "ANSI 7.8.8 (a transfer out of a cleanup replaces the protected "
     "form's completion)"},
    // An unaimed return-from reaches the top as an unwind, not an error —
    // D13's whole point, and the third channel's only producer besides
    // unwind-protect.
    {"return-from.unaimed", "(return-from nowhere 4)", expect_unwind_fixnum{4},
     provenance_kind::spec_derived,
     "D13 (control flow does not travel in the error channel)"},
    // defun — arity checking and the undefined-function diagnostic; neither
    // is reachable through ansi-test's adaptable defun.lsp subset.
    {"defun.wrong-arity", "(defun f (x) x) (f 1 2)", expect_error{},
     provenance_kind::spec_derived,
     "ANSI 3.1.2.1.2.4 (wrong number of arguments is an error)"},
    {"call.undefined-function", "(nosuchfunction 1)", expect_error{},
     provenance_kind::spec_derived,
     "ANSI 3.1.2.1.2.4 (an undefined function is an error)"},
    // The recursive-defun acceptance witness (DIV-0009), as a corpus entry:
    // the callee resolves in the function slot at call time, so a body
    // that names itself finds the definition being installed.
    {"defun.recursive",
     "(defun conformance-len (l) (if (null l) 0 (+ 1 (conformance-len (cdr "
     "l))))) (conformance-len '(a b c))",
     expect_fixnum{3}, provenance_kind::spec_derived,
     "DIV-0009 (recursive defun, closed by decision D12)"},
}};
// end spec_derived

/// C1: externally checked callable-value and lexical-exit witnesses.
inline constexpr std::array<corpus_case, 41> function_values{
    {{"lambda.direct", "((lambda (x) (* x x)) 5)", expect_fixnum{25},
      provenance_kind::spec_derived, "CLHS 3.1.2.1.2.4 Lambda Forms"},
     {"lambda.expression", "(funcall (lambda (x) (* x x)) 5)",
      expect_fixnum{25}, provenance_kind::spec_derived, "CLHS LAMBDA, FUNCALL"},
     {"lambda.sharp", "(funcall #'(lambda (x) (+ x 1)) 8)", expect_fixnum{9},
      provenance_kind::spec_derived, "CLHS FUNCTION"},
     {"lambda.long-function", "(funcall (function (lambda (x) (+ x 1))) 8)",
      expect_fixnum{9}, provenance_kind::spec_derived, "CLHS FUNCTION"},
     {"lambda.empty-body", "(if (null ((lambda ()))) 1 0)", expect_fixnum{1},
      provenance_kind::spec_derived, "CLHS LAMBDA"},
     {"lambda.nil-parameters", "((lambda nil 7))", expect_fixnum{7},
      provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
     {"lambda.sequence", "((lambda (x) x 1 2) 99)", expect_fixnum{2},
      provenance_kind::spec_derived, "CLHS LAMBDA"},
     {"function.builtin", "(funcall #'+ 3 4)", expect_fixnum{7},
      provenance_kind::spec_derived, "CLHS FUNCALL"},
     {"function.long-form", "(funcall (function +) 3 4)", expect_fixnum{7},
      provenance_kind::spec_derived, "CLHS FUNCTION"},
     {"function.symbol-designator", "(funcall '+ 3 4)", expect_fixnum{7},
      provenance_kind::spec_derived, "CLHS Function Designators"},
     {"function.argument", "((lambda (f) (funcall f 3 4)) #'+)",
      expect_fixnum{7}, provenance_kind::spec_derived, "CLHS FUNCALL"},
     {"function.lisp2", "(defun f () 9) ((lambda (f) (+ f (funcall #'f))) 4)",
      expect_fixnum{13}, provenance_kind::spec_derived,
      "CLHS 3.1.1.1 Lexical Environments"},
     {"function.named", "(defun sq (x) (* x x)) (funcall #'sq 5)",
      expect_fixnum{25}, provenance_kind::spec_derived, "CLHS DEFUN, FUNCTION"},
     {"closure.escaping", "(funcall ((lambda (x) (lambda (y) (+ x y))) 10) 5)",
      expect_fixnum{15}, provenance_kind::spec_derived,
      "CLHS 3.1.4 Closures and Lexical Binding"},
     {"closure.independent",
      "((lambda (a b) (+ (funcall a 1) (funcall b 2))) ((lambda (x) (lambda "
      "(y) (+ x y))) 10) ((lambda (x) (lambda (y) (+ x y))) 20))",
      expect_fixnum{33}, provenance_kind::spec_derived,
      "CLHS 3.1.4 Closures and Lexical Binding"},
     {"apply.spread", "(apply #'+ 1 2 (list 3 4))", expect_fixnum{10},
      provenance_kind::spec_derived, "CLHS APPLY"},
     {"apply.only-list", "(apply #'+ (list 1 2))", expect_fixnum{3},
      provenance_kind::spec_derived, "CLHS APPLY"},
     {"apply.empty", "(apply #'+ nil)", expect_fixnum{0},
      provenance_kind::spec_derived, "CLHS APPLY"},
     {"apply.empty-with-prefix", "(apply #'+ 7 nil)", expect_fixnum{7},
      provenance_kind::spec_derived, "CLHS APPLY"},
     {"apply.symbol", "(apply '+ (list 3 4))", expect_fixnum{7},
      provenance_kind::spec_derived, "CLHS APPLY"},
     {"apply.closure", "(apply (lambda (x y) (+ x y)) 3 (list 4))",
      expect_fixnum{7}, provenance_kind::spec_derived, "CLHS APPLY"},
     {"funcall.first-class", "(funcall #'funcall #'+ 3 4)", expect_fixnum{7},
      provenance_kind::spec_derived, "CLHS FUNCALL"},
     {"apply.first-class", "(funcall #'apply #'+ (list 3 4))", expect_fixnum{7},
      provenance_kind::spec_derived, "CLHS APPLY"},
     {"function.argument-order",
      "(defun mark () 0) (funcall (progn (defun mark () 1) #'+) (progn (defun "
      "mark () 2) 3) (mark))",
      expect_fixnum{5}, provenance_kind::spec_derived,
      "CLHS 3.1.2.1.2.3 Function Forms"},
     {"closure.block-activation",
      "(block done (+ 100 (funcall (lambda (f) (block done (funcall f))) "
      "(lambda () (return-from done 42)))))",
      expect_fixnum{42}, provenance_kind::spec_derived,
      "CLHS BLOCK, RETURN-FROM"},
     {"closure.block-cleanup",
      "(defun mark () 0) (+ (block done (unwind-protect (funcall (lambda () "
      "(return-from done 7))) (defun mark () 3))) (mark))",
      expect_fixnum{10}, provenance_kind::spec_derived,
      "CLHS UNWIND-PROTECT, RETURN-FROM"},
     {"funcall.non-callable", "(funcall 5)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"funcall.undefined", "(funcall 'nosuchfunction)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"function.undefined", "(funcall #'nosuchfunction)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"funcall.missing", "(funcall)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"apply.missing-list", "(apply #'+)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"apply.non-list", "(apply #'+ 3)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"apply.improper", "(apply #'+ (cons 1 2))", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"lambda.arity", "((lambda (x y) (+ x y)) 1)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"function.invalid", "(function 42)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"function.excess-operands", "(function + 1)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"lambda.duplicate", "(lambda (x x) x)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"lambda.invalid-parameters", "(lambda x x)", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"closure.expired-block",
      "(funcall (block b (lambda () (return-from b 42))))", expect_error{},
      provenance_kind::spec_derived,
      "CLHS FUNCTION, FUNCALL, APPLY, ordinary lambda lists, RETURN-FROM"},
     {"closure.recursive-activation",
      "(defun walk (n out) (if (= n 0) (funcall out) (+ 100 (walk 0 (lambda () "
      "(return-from walk 42)))))) (walk 1 nil)",
      expect_fixnum{42}, provenance_kind::spec_derived,
      "CLHS BLOCK, RETURN-FROM, lexical scope"},
     {"closure.expired-same-name",
      "(block b (funcall (block b (lambda () (return-from b 42)))))",
      expect_error{}, provenance_kind::spec_derived,
      "CLHS RETURN-FROM exceptional situations"}}};

/// C2a: ordinary optional and rest parameter binding (CLHS 3.4.1).
inline constexpr std::array<corpus_case, 41> optional_rest{{
    {"optional.nil-default", "((lambda (&optional x) (if x 1 0)))",
     expect_fixnum{0}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.atom-supplied", "((lambda (&optional x) x) 9)", expect_fixnum{9},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.default", "((lambda (&optional (x 5)) x))", expect_fixnum{5},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.explicit-nil",
     "(funcall (lambda (&optional (x 5 supplied)) (if supplied (if x 1 2) 3)) "
     "nil)",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.absent-supplied-p",
     "((lambda (&optional (x 5 supplied)) (if supplied 1 x)))",
     expect_fixnum{5}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.supplied-p",
     "((lambda (&optional (x 5 supplied)) (if supplied x 0)) 7)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.empty-init", "((lambda (&optional (x)) (if x 1 0)))",
     expect_fixnum{0}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.previous-required", "((lambda (x &optional (y (+ x 2))) y) 3)",
     expect_fixnum{5}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.previous-optional", "((lambda (&optional (x 3) (y (+ x 2))) y))",
     expect_fixnum{5}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.previous-flag",
     "((lambda (&optional (x nil p) (y (if p 1 2))) y) nil)", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.lexical", "((lambda (x) ((lambda (&optional (y x)) y))) 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.callee-scope",
     "(defun f (&optional (y x)) y) ((lambda (x) (f)) 8)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.skip-default", "((lambda (&optional (x (car 5))) x) 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.default-error", "((lambda (&optional (x (car 5))) x))",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.default-unwind",
     "(block out ((lambda (&optional (x (return-from out 7))) 0)))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.cleanup",
     "(defun mark () 0) (+ (block out (unwind-protect ((lambda (&optional (x "
     "(return-from out 7))) 0)) (defun mark () 3))) (mark))",
     expect_fixnum{10}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.default-order",
     "(defun mark () 0) ((lambda (&optional (x (progn (defun mark () 1) 0)) (y "
     "(mark))) y))",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.closure-init",
     "(funcall ((lambda (x &optional (f (lambda () x))) f) 6))",
     expect_fixnum{6}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.named",
     "(defun f (x &optional (y (+ x 1) p)) (if p y (+ y 10))) (f 2)",
     expect_fixnum{13}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.apply",
     "(apply (lambda (x &optional (y (+ x 1))) (+ x y)) (list 3))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.empty", "((lambda (&rest xs) (if (null xs) 1 0)))", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.order",
     "((lambda (&rest xs) (+ (* 10 (car xs)) (car (cdr xs)))) 3 4)",
     expect_fixnum{34}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.required", "((lambda (x &rest xs) (+ x (car xs))) 3 4 5)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.optional",
     "((lambda (x &optional (y 2) &rest xs) (+ x y (car xs))) 1 3 4)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.empty-after-optional",
     "((lambda (&optional (x 2) &rest xs) (if (null xs) x 0)))",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.named-apply",
     "(defun f (x &rest xs) (+ x (apply #'+ xs))) (apply #'f 1 (list 2 3))",
     expect_fixnum{6}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.too-few", "((lambda (x &optional y) x))", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.too-many", "((lambda (&optional x) x) 1 2)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.duplicate", "(lambda (x &optional x) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.duplicate-flag", "(lambda (x &optional (y nil x)) y)",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.same-name-and-flag", "(lambda (&optional (x nil x)) x)",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.duplicate-marker", "(lambda (&optional x &optional y) x)",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.malformed", "(lambda (&optional (x 1 p 2)) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.constant", "(lambda (&optional t) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.keyword-name", "(lambda (&optional (:x 1)) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.invalid-flag", "(lambda (&optional (x 1 t)) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.missing-name", "(lambda (&rest) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.extra-name", "(lambda (&rest x y) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.misordered", "(lambda (&rest xs &optional x) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"rest.duplicate", "(lambda (x &rest x) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"optional.empty-spec", "(lambda (&optional ()) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
}};

/// C2b: ordinary keyword and aux parameter binding (CLHS 3.4.1).
inline constexpr std::array<corpus_case, 55> keyword_aux{{
    {"key.default", "((lambda (&key (x 5)) x))", expect_fixnum{5},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.supplied", "((lambda (&key x) x) :x 7)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.nil-default", "((lambda (&key x) (if x 1 0)))", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.supplied-nil", "((lambda (&key (x 5 p)) (if p (if x 1 2) 3)) :x nil)",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.absent-flag", "((lambda (&key (x 5 p)) (if p 1 x)))",
     expect_fixnum{5}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.explicit", "((lambda (&key ((:external x) 5)) x) :external 9)",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.symbol-name", "((lambda (&key ((foo x) 5)) x) 'foo 9)",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.constant-name", "((lambda (&key ((nil x) 5)) x) nil 9)",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.t-name", "((lambda (&key ((t x) 5)) x) t 9)", expect_fixnum{9},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.leftmost", "((lambda (&key x) x) :x 1 :x 2)", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.duplicate-names", "(lambda (&key ((:x a)) ((:x b))) (+ a b))",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.defaults-sequential",
     "((lambda (a &key (b (+ a 1)) (c (+ b 1))) c) 2)", expect_fixnum{4},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.previous-flag", "((lambda (&key (a nil p) (b (if p 7 8))) b) :a nil)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.no-eager-default", "((lambda (&key (x (car 1))) x) :x 9)",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.lexical", "((lambda (a) ((lambda (&key (b a)) b))) 7)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.optional-consumption",
     "((lambda (&optional a &key (x 3)) (if (eq a :x) x 0)) :x)",
     expect_fixnum{3}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.rest", "((lambda (&rest xs &key x) (+ x (car (cdr xs)))) :x 3)",
     expect_fixnum{6}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.rest-before-default",
     "((lambda (&rest xs &key (x (if (null xs) 5 6))) x))", expect_fixnum{5},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.empty", "((lambda (&key) 7))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.allow-other-keys",
     "((lambda (&key x &allow-other-keys) x) :unknown 3 :x 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.callsite-allow",
     "((lambda (&key x) x) :unknown 3 :allow-other-keys t :x 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.callsite-allow-false",
     "((lambda (&key x) x) :unknown 3 :allow-other-keys nil)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.allow-first-false",
     "((lambda (&key x) x) :unknown 3 :allow-other-keys nil :allow-other-keys "
     "t)",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.allow-first-true",
     "((lambda (&key) 8) :unknown 3 :allow-other-keys t :allow-other-keys nil)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.allow-variable",
     "((lambda (&key allow-other-keys) (if allow-other-keys 1 0)) "
     ":allow-other-keys t :unknown 3)",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.allow-nonkeyword", "((lambda (&key &allow-other-keys) 7) 3 4)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.unknown", "((lambda (&key x) x) :y 3)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.empty-rejects", "((lambda (&key) 7) :x 3)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.odd-tail", "((lambda (&key &allow-other-keys) 7) :x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.optional-odd-tail", "((lambda (&optional x &key y) y) :y 7)",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.default-unwind",
     "(block out ((lambda (&key (x (return-from out 9))) 0)))",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.apply", "(apply (lambda (&key x) x) (list :x 7))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.named", "(defun f (&key (x 5)) x) (funcall #'f :x 9)",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.nil", "((lambda (&aux x) (if x 1 0)))", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.sequential", "((lambda (a &aux (b (+ a 1)) (c (+ b 2))) c) 4)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.key", "((lambda (&key (a 2) &aux (b (+ a 1))) b) :a 5)",
     expect_fixnum{6}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.rest", "((lambda (&rest xs &aux (a (car xs))) a) 9)",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.default-closure",
     "(funcall ((lambda (x &aux (f (lambda () x))) f) 7))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.order",
     "(defun mark () 0) ((lambda (&key (x (progn (defun mark () 1) 0)) &aux (a "
     "(progn (defun mark () 2) 0)) (b (mark))) b))",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.unwind", "(block out ((lambda (&aux (x (return-from out 9))) 0)))",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.duplicate-variable", "(lambda (&key x (x 1)) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.duplicate-flag", "(lambda (p &key (x nil p)) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.bad-explicit-name", "(lambda (&key ((3 x))) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.bad-pair", "(lambda (&key ((:x x y))) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.bad-variable", "(lambda (&key ((:x nil))) 0)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.duplicate-marker", "(lambda (&key x &key y) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.misplaced-optional", "(lambda (&key x &optional y) x)",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.misplaced-rest", "(lambda (&key x &rest xs) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.misplaced-allow", "(lambda (&allow-other-keys) 0)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.after-allow", "(lambda (&key &allow-other-keys x) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.shadowing", "((lambda (x &aux (x (+ x 1)) (x (+ x 1))) x) 5)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.malformed", "(lambda (&aux (x 1 p)) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.misordered", "(lambda (&aux x &key y) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"aux.too-many", "((lambda (&aux x) x) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 3.4.1 Ordinary Lambda Lists"},
    {"key.duplicate-argument-order",
     "(defun mark () 0) ((lambda (&key x &aux (y (mark))) (+ (* 10 x) y)) :x "
     "(progn (defun mark () 1) 3) :x (progn (defun mark () 2) 4))",
     expect_fixnum{32}, provenance_kind::spec_derived,
     "CLHS 3.1.2.1.2.3 and 3.4.1"},
}};

/// C3: lexical bindings, shared locations and assignment.
inline constexpr std::array<corpus_case, 47> lexical_bindings{{
    {"let.empty", "(let () 7)", expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.empty-body", "(if (null (let ())) 1 0)", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.omitted", "(let (x) (if (null x) 1 0))", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.parallel", "(let ((x 3)) (let ((x 1) (y x)) y))", expect_fixnum{3},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.self-init", "(let ((x (+ x 1))) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.init-order",
     "(defun mark () 0) (let ((x (progn (defun mark () 1) 0)) (y (mark))) y)",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.sequence", "(let ((x 1)) x (+ x 2))", expect_fixnum{3},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let-star.empty", "(let* () 7)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let-star.empty-body", "(if (null (let* ())) 1 0)", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let-star.omitted", "(let* (x (y (if x 1 2))) y)", expect_fixnum{2},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let-star.sequential", "(let* ((x 1) (y (+ x 2))) y)", expect_fixnum{3},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let-star.shadow", "(let* ((x 2) (x (+ x 1))) x)", expect_fixnum{3},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.empty", "(if (null (setq)) 1 0)", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.global-create", "(setq g 3)", expect_fixnum{3},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.global-update", "(setq g 1) (setq g 2) g", expect_fixnum{2},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.global-from-local", "(let ((x 1)) (setq g (+ x 2))) g",
     expect_fixnum{3}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.ordered", "(setq x 1 y (+ x 2))", expect_fixnum{3},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.repeated", "(let ((x 1)) (setq x 2 x (+ x 1)) x)", expect_fixnum{3},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.lexical", "(let ((x 1)) (setq x 7) x)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.nearest", "(let ((x 1)) (+ (let ((x 2)) (setq x 3) x) x))",
     expect_fixnum{4}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.lexical-before-global",
     "(setq x 1) (+ (let ((x 2)) (setq x 3) x) x)", expect_fixnum{4},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.rhs-before-write",
     "(let ((x 1)) (setq x (progn (setq x 2) (+ x 1))) x)", expect_fixnum{3},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.lisp2", "(defun f () 2) (setq f 5) (+ f (f))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"closure.shared-location",
     "((lambda (fs) (+ (funcall (car fs)) (progn (funcall (car (cdr fs)) 9) "
     "(funcall (car fs))))) ((lambda (x) (list (lambda () x) (lambda (y) (setq "
     "x y)))) 1))",
     expect_fixnum{10}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"closure.independent-locations",
     "(defun make-pair (x) (list (lambda () x) (lambda (y) (setq x y)))) (let "
     "((a (make-pair 1)) (b (make-pair 2))) (funcall (car (cdr a)) 9) (+ "
     "(funcall (car a)) (funcall (car b))))",
     expect_fixnum{11}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"closure.optional-capture",
     "(let ((f ((lambda (x &optional (f (lambda () x))) (setq x 9) f) 1))) "
     "(funcall f))",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"closure.aux-shadow",
     "((lambda (x &aux (f (lambda () x)) (x 2)) (setq x 3) (funcall f)) 1)",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"closure.let-shadow",
     "(let ((x 1)) (let ((f (lambda () x))) (let ((x 2)) (setq x 3)) (funcall "
     "f)))",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"closure.let-star-capture",
     "(let* ((x 1) (f (lambda () x)) (x 2)) (setq x 3) (funcall f))",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"closure.lexical-blocks",
     "(block done (let ((f (lambda () (return-from done 7)))) (block done "
     "(funcall f))))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.unwind-before-write",
     "(setq g 1) (+ (block out (setq g (return-from out 7))) g)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.init-unwind", "(block out (let ((x (return-from out 7))) 0))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let-star.init-unwind",
     "(block out (let* ((x 1) (y (return-from out x))) 0))", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.odd", "(setq x 1 y)", expect_error{}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.constant-nil", "(setq nil 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.constant-t", "(setq t 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.keyword", "(setq :x 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"setq.non-name", "(setq 3 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.duplicate", "(let ((x 1) (x 2)) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.bad-binding", "(let ((x 1 2)) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.bad-list", "(let x 1)", expect_error{}, provenance_kind::spec_derived,
     "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.bad-name", "(let ((nil 1)) 2)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let-star.bad-binding", "(let* ((x 1 2)) x)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let-star.bad-name", "(let* (:x) 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"variable.unbound", "unbound-global-variable", expect_error{},
     provenance_kind::spec_derived, "CLHS LET, LET*, SETQ and 3.1.4"},
    {"let.lambda-keyword-name", "(let ((&optional 3)) &optional)",
     expect_fixnum{3}, provenance_kind::spec_derived, "CLHS LET, LET*"},
    {"let-star.lambda-keyword-name", "(let* ((&key 2) (&key (+ &key 1))) &key)",
     expect_fixnum{3}, provenance_kind::spec_derived, "CLHS LET, LET*"},
}};

/// C4: declarations, special variables and dynamic extent.
inline constexpr std::array<corpus_case, 41> special_variables{{
    {"defvar.init", "(defvar c4-x 3) c4-x", expect_fixnum{3},
     provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"defvar.preserve", "(defvar c4-x 3) (defvar c4-x 9) c4-x",
     expect_fixnum{3}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"defvar.no-init", "(defvar c4-x) c4-x", expect_error{},
     provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"defvar.no-init-preserve", "(setq c4-x 3) (defvar c4-x) c4-x",
     expect_fixnum{3}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"defvar.skip-init", "(defvar c4-x 3) (defvar c4-x (car 1)) c4-x",
     expect_fixnum{3}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"defparameter.replace", "(defparameter c4-x 3) (defparameter c4-x 9) c4-x",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.let",
     "(defvar c4-x 1) (defun c4-read () c4-x) (let ((c4-x 7)) (c4-read))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.restore", "(defvar c4-x 1) (let ((c4-x 7)) c4-x) c4-x",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.unbound-bind", "(defvar c4-x) (let ((c4-x 7)) c4-x)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.unbound-restore", "(defvar c4-x) (let ((c4-x 7)) c4-x) c4-x",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.parameter",
     "(defvar c4-x 1) (defun c4-read () c4-x) ((lambda (c4-x) (c4-read)) 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.optional",
     "(defvar c4-x 1) ((lambda (&optional (c4-x 8) (y c4-x)) y))",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.keyword", "(defvar c4-x 1) ((lambda (&key (c4-x 8) (y c4-x)) y))",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.aux", "(defvar c4-x 1) ((lambda (&aux (c4-x 8) (y c4-x)) y))",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.rest", "(defvar c4-x 1) ((lambda (&rest c4-x) (car c4-x)) 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.supplied-p",
     "(defvar c4-p 0) ((lambda (&optional (x 1 c4-p)) (if c4-p x 9)) 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.let-star", "(defvar c4-x 1) (let* ((c4-x 7) (y c4-x)) y)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.parallel", "(defvar c4-x 1) (let ((c4-x 7) (y c4-x)) y)",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.setq",
     "(defvar c4-x 1) (defun c4-read () c4-x) (let ((c4-x 7)) (setq c4-x 8) "
     "(c4-read))",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.setq-restore",
     "(defvar c4-x 1) (let ((c4-x 7)) (setq c4-x 8)) c4-x", expect_fixnum{1},
     provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.closure",
     "(defvar c4-x 1) (let ((f (let ((c4-x 7)) (lambda () c4-x)))) (let ((c4-x "
     "9)) (funcall f)))",
     expect_fixnum{9}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"lexical.closure",
     "(let ((c4-x 1)) (let ((f (lambda () c4-x))) (let ((c4-x 9)) (funcall "
     "f))))",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.let",
     "(let ((c4-x 1)) (declare (special c4-x)) (funcall (lambda () c4-x)))",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.free",
     "(setq c4-x 2) (let ((c4-x 1)) ((lambda () (declare (special c4-x)) "
     "c4-x)))",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.shadow",
     "(let ((c4-x 1)) (declare (special c4-x)) (let ((c4-x 2)) c4-x))",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.shadow-closure",
     "(let ((c4-x 1)) (declare (special c4-x)) (let ((c4-x 2)) (funcall "
     "(lambda () c4-x))))",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.lambda",
     "(setq c4-x 2) ((lambda (c4-x) (declare (special c4-x)) (funcall (lambda "
     "() c4-x))) 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.defun",
     "(setq c4-x 2) (defun c4-f (c4-x) (declare (special c4-x)) (funcall "
     "(lambda () c4-x))) (c4-f 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.init-outside",
     "(let ((c4-x 2)) (let ((c4-x c4-x)) (declare (special c4-x)) c4-x))",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.default-scope",
     "(setq c4-x 1) ((lambda (c4-x &optional (y c4-x)) (declare (special "
     "c4-x)) y) 8)",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.free-init",
     "(setq c4-x 1) (let ((c4-x 2)) ((lambda (&optional (y c4-x)) (declare "
     "(special c4-x)) y)))",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.not-spelling",
     "(let ((*c4-x* 3)) (let ((f (lambda () *c4-x*))) (let ((*c4-x* 8)) "
     "(funcall f))))",
     expect_fixnum{3}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.nonlocal",
     "(defvar c4-x 1) (block done (let ((c4-x 7)) (unwind-protect (return-from "
     "done 4) (setq c4-x 8)))) c4-x",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.cleanup-sees-binding",
     "(defvar c4-x 1) (setq c4-y 0) (block done (let ((c4-x 7)) "
     "(unwind-protect (return-from done 4) (setq c4-y c4-x)))) c4-y",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.nested",
     "(defvar c4-x 1) (let ((c4-x 7)) (let ((c4-x 8)) c4-x) c4-x)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.repeated",
     "(defvar c4-x 1) (defun c4-f (c4-x) c4-x) (c4-f 8) c4-x", expect_fixnum{1},
     provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"special.later-proclamation",
     "(let ((c4-x 2)) (defun c4-old (c4-x) (funcall (lambda () c4-x)))) "
     "(defvar c4-x 1) (let ((c4-x 9)) (c4-old 8))",
     expect_fixnum{8}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"defvar.bad-name", "(defvar nil 1)", expect_error{},
     provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"defparameter.missing", "(defparameter c4-x)", expect_error{},
     provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.bad-name", "(let () (declare (special :x)) 1)",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
    {"declaration.misplaced", "(progn (declare (special c4-x)) 1)",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS DEFVAR, DEFPARAMETER, SPECIAL and 3.3.4"},
}};

/// C5a: host conditional macro expansion.
inline constexpr std::array<corpus_case, 36> host_conditionals{{
    {"when.empty", "(if (when t) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"when.false", "(if (when nil (car 1)) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"when.value", "(when 0 1 7)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"unless.empty", "(if (unless nil) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"unless.true", "(if (unless t (car 1)) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"unless.value", "(unless nil 1 7)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"and.empty", "(if (and) 1 0)", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"and.single", "(and 7)", expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"and.short-circuit", "(if (and nil (car 1)) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"and.value", "(and 0 1 7)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"and.final-nil", "(if (and 1 nil) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"or.empty", "(if (or) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"or.single", "(or 7)", expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"or.short-circuit", "(or 7 (car 1))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"or.zero-is-true", "(or 0 (car 1))", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"or.later", "(or nil nil 7)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"or.all-false", "(if (or nil nil) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"or.once",
     "(setq n 0) (setq x (or (progn (setq n (+ n 1)) 9) (car 1))) (+ (* x 10) "
     "n)",
     expect_fixnum{91}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"or.no-capture", "(let ((or-temp 5)) (or nil or-temp))", expect_fixnum{5},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.nested", "(when (and t (or nil t)) (unless nil (or nil 7)))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.lambda-body", "((lambda (x) (when x (or nil 7))) t)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.optional-init", "((lambda (&optional (x (or nil 7))) x))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.keyword-init", "((lambda (&key (x (and t 7))) x))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.aux-init", "((lambda (&aux (x (when t 7))) x))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.let-init", "(let ((x (or nil 7))) x)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.let-star-init", "(let* ((x 6) (y (when t (+ x 1)))) y)",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.setq", "(let ((x 1)) (setq x (or nil 7)) x)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.global-init", "(defvar x (when t 7)) x", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.quote", "(if (eq (car (quote (when t 7))) (quote when)) 1 0)",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.nested-quote",
     "(if (eq (car (car (quote ((or nil 7))))) (quote or)) 1 0)",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.key-syntax", "((lambda (&key ((when x) (or nil 7))) x))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.key-syntax-supplied",
     "((lambda (&key ((when x) (or nil 7))) x) (quote when) 4)",
     expect_fixnum{4}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.special",
     "(let ((x 2)) (declare (special x)) (when t (funcall (lambda () x))))",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"macro.unwind", "(block done (or nil (return-from done 7) (car 1)))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS WHEN, UNLESS, AND and OR"},
    {"when.missing-test", "(when)", expect_error{},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
    {"unless.missing-test", "(unless)", expect_error{},
     provenance_kind::spec_derived, "CLHS WHEN, UNLESS, AND and OR"},
}};

inline constexpr std::array<corpus_case, 36> backquote_gensym{{
    {"backquote.literal", "(car `(1 2))", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.atom", "`7", expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.unquote", "(let ((x 7)) `,x)", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.element", "(let ((x 7)) (car (cdr `(1 ,x 3))))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.expression", "(car `(,(+ 3 4)))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.splice", "(car (cdr `(1 ,@(list 7 8) 9)))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.splice-empty", "(car `(,@nil 7))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.splice-once",
     "(setq n 0) `(,@(progn (setq n (+ n 1)) (list 7 8))) n", expect_fixnum{1},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.ordered",
     "(setq n 0) `(,(setq n (+ n 1)) ,@(progn (setq n (* n 10)) (list n)) "
     ",(setq n (+ n 1))) n",
     expect_fixnum{11}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.quoted-symbol", "(if (eq (car `(x)) (quote x)) 1 0)",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.nested-expression", "(let ((x 7)) (car (car `(,`(,x)))))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.defer-one-comma", "(setq n 0) ``(,(setq n 1)) n",
     expect_fixnum{0}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.double-comma", "(setq n 0) ``(,,(setq n 1)) n",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.defer-two-commas", "(setq n 0) ```(,,(setq n 1)) n",
     expect_fixnum{0}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.triple-comma", "(setq n 0) ```(,,,(setq n 1)) n",
     expect_fixnum{1}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.defer-splice", "(setq n 0) ``(,@(progn (setq n 1) (list 7))) n",
     expect_fixnum{0}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.host-expression", "(car `(,(or nil 7)))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"dotted.quote", "(cdr (quote (1 . 7)))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"dotted.proper-tail", "(car (cdr (quote (1 . (7 8)))))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.dotted-literal", "(cdr `(1 . 7))", expect_fixnum{7},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.dotted-unquote", "(let ((x 7)) (cdr `(1 . ,x)))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.dotted-splice-prefix", "(cdr (cdr `(,@(list 1 2) . 7)))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.fresh", "(if (eq (gensym) (gensym)) 1 0)", expect_fixnum{0},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.explicit-fresh", "(if (eq (gensym 0) (gensym 0)) 1 0)",
     expect_fixnum{0}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.no-capture", "(let ((g0 7)) (if (eq (gensym 0) (quote g0)) 1 g0))",
     expect_fixnum{7}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.counter",
     "(let ((*gensym-counter* 0)) (gensym) (gensym) *gensym-counter*)",
     expect_fixnum{2}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.prefix-counter",
     "(let ((*gensym-counter* 4)) (gensym \"X\") *gensym-counter*)",
     expect_fixnum{5}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.explicit-counter",
     "(let ((*gensym-counter* 4)) (gensym 7) *gensym-counter*)",
     expect_fixnum{4}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.bad-argument", "(gensym (quote x))", expect_error{},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.negative", "(gensym -1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.arity", "(gensym 1 2)", expect_error{},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"gensym.bad-counter", "(let ((*gensym-counter* (quote x))) (gensym))",
     expect_error{}, provenance_kind::spec_derived,
     "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"dotted.missing-head", "(quote (. 1))", expect_error{},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"dotted.missing-tail", "(quote (1 .))", expect_error{},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"dotted.extra-tail", "(quote (1 . 2 3))", expect_error{},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
    {"backquote.root-splice", "`,@(list 1)", expect_error{},
     provenance_kind::spec_derived, "CLHS 2.4.1, 2.4.6 and GENSYM"},
}};

} // namespace smd::cl::conformance

#endif
