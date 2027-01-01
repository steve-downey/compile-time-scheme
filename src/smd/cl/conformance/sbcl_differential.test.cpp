// src/smd/cl/conformance/sbcl_differential.test.cpp               -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// The guarded half of decision D16's differential oracle: cross-checks the
// corpus's fixnum- and boolean-valued cases against a real SBCL, whose
// version is probed and reported at the top of each run — the pinned
// oracle build a reported divergence would be attributed to, exactly as
// `compile-time-forth`'s `gforth_diff` pins the gforth version it runs
// against.
//
// This is a genuine runtime test: shelling out to a subprocess has no
// constexpr twin, and none is claimed. It is a member of the default suite
// (`make test`) per the orchestrator's decision, so it must SKIP rather
// than fail when `sbcl` is not on `PATH` — an environment without SBCL
// installed stays green, because a missing oracle is a fact about the
// environment, not a defect in this project.
//
// Correction (A5, docs/divergences/DIV-0034): despite the name and the
// paragraph above, `check_against_sbcl` here compares SBCL's output
// against `expected_sbcl_text(c)` — the corpus's own hand-transcribed
// expectation string — and never calls `evaluate_program` or any other
// `cl` entry point. What this file validates is the corpus, not `cl`
// against SBCL. The reader-layer differential the name promises lives in
// `conformance/reader_differential.test.cpp` (A4, broadened A5); the
// evaluator layer still has only this corpus check. See DIV-0034 for why
// the name outran the code: this file predates `smd::cl::printer`, so
// comparing `cl`'s own output was not available when it was written.

#include <smd/cl/conformance/sbcl_oracle.hpp>
#include <smd/cl/conformance/sbcl_oracle.hpp> // test 2nd include OK

#include <smd/cl/conformance/corpus.hpp>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <span>
#include <string>
#include <variant>

using smd::cl::conformance::ansi_test_adapted;
using smd::cl::conformance::corpus_case;
using smd::cl::conformance::expect_boolean;
using smd::cl::conformance::expect_fixnum;
using smd::cl::conformance::find_sbcl_version;
using smd::cl::conformance::sbcl_prin1;
using smd::cl::conformance::spec_derived;

namespace {

/// Returns what SBCL's `prin1` must print for @p c's expectation, or
/// `nullopt` if @p c's channel is not one this informal check compares: a
/// diagnosed error or an unwind has no single SBCL condition text this
/// check normalizes against, and `expect_any_symbol` names no specific
/// text to compare.
[[nodiscard]] auto expected_sbcl_text(corpus_case const &c)
    -> std::optional<std::string> {
    if (auto const *fixnum = std::get_if<expect_fixnum>(&c.expect)) {
        return std::to_string(fixnum->value);
    }
    if (auto const *boolean = std::get_if<expect_boolean>(&c.expect)) {
        return boolean->truthy ? std::string{"T"} : std::string{"NIL"};
    }
    return std::nullopt;
}

/// Wraps @p source — one or more top-level forms — in one `progn`, so a
/// two-form corpus entry (a `defun` followed by a call) reaches SBCL as a
/// single `--eval` argument, and evaluates it with SBCL's interpreter.
///
/// `cl` runs each form as it reaches it. SBCL's default evaluator compiles
/// the whole `progn` as one unit, and its compiler may then assume that a
/// global function keeps the definition the unit gave it, even when a later
/// argument form redefines it. A corpus case that redefines a function
/// mid-call checks evaluation order, so the oracle must not make that
/// assumption. See docs/divergences/DIV-0038.
[[nodiscard]] auto as_one_form(std::string_view source) -> std::string {
    return "(let ((sb-ext:*evaluator-mode* :interpret)) (eval '(progn " +
           std::string(source) + ")))";
}

/// Checks every scalar-valued case of @p table against SBCL, skipping
/// (never failing on) any case whose channel this check does not compare.
void check_against_sbcl(std::span<corpus_case const> table) {
    for (auto const &c : table) {
        auto const expected = expected_sbcl_text(c);
        if (!expected.has_value()) {
            continue;
        }
        INFO(c.name);
        INFO(c.origin);
        auto form = as_one_form(c.source);
        if (c.name == "closure.optional-capture") {
            // SBCL 2.2.9's compiler copies a required parameter into the
            // default's closure. Its interpreter observes the shared location
            // required by CLHS 3.1.4; see the architecture's lexical-bindings
            // section.
            form = "(let ((sb-ext:*evaluator-mode* :interpret)) (eval '" +
                   form + "))";
        }
        // The oracle prints its argument, which makes a naked PROGN a
        // non-top-level expression. EVAL preserves the source program's
        // top-level proclamation and later macro-definition visibility.
        auto const actual = sbcl_prin1("(eval '" + form + ")");
        REQUIRE(actual.has_value());
        CHECK(*actual == *expected);
    }
}

} // namespace

TEST_CASE("SbclDifferentialTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("SbclDifferentialTest - AnsiTestAdaptedCasesAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; differential check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(ansi_test_adapted);
}

TEST_CASE("SbclDifferentialTest - SpecDerivedCasesAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; differential check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(spec_derived);
}

TEST_CASE("SbclDifferentialTest - FunctionValuesAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; differential check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::function_values);
}

TEST_CASE("SbclDifferentialTest - OptionalAndRestAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::optional_rest);
}

TEST_CASE("SbclDifferentialTest - KeywordAndAuxAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::keyword_aux);
}

TEST_CASE("SbclDifferentialTest - LexicalBindingsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::lexical_bindings);
}

TEST_CASE("SbclDifferentialTest - SpecialVariablesAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::special_variables);
}

TEST_CASE("SbclDifferentialTest - HostConditionalsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::host_conditionals);
}

TEST_CASE("SbclDifferentialTest - BackquoteAndGensymAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value())
        SKIP("sbcl not found on PATH; corpus check skipped");
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::backquote_gensym);
}

TEST_CASE("SbclDifferentialTest - MacroFunctionsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::macro_functions);
}

TEST_CASE("SbclDifferentialTest - MacroIntegrationAgreesWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::macro_integration);
}

TEST_CASE(
    "SbclDifferentialTest - OracleSeesARedefinitionDuringArgumentEvaluation") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; oracle check skipped");
    }
    INFO("oracle: " << *version);
    // DIV-0038's witness: the &aux initializer runs after every argument,
    // so it sees mark's last definition. SBCL's compiler returns 30 here.
    auto const actual = sbcl_prin1(as_one_form(
        "(defun mark () 0) ((lambda (&key x &aux (y (mark))) (+ (* 10 x) y)) "
        ":x (progn (defun mark () 1) 3) :x (progn (defun mark () 2) 4))"));
    REQUIRE(actual.has_value());
    CHECK(*actual == "32");
}

TEST_CASE("SbclDifferentialTest - NonlocalControlAgreesWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::nonlocal_control);
}

TEST_CASE("SbclDifferentialTest - MultipleValuesAgreesWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::multiple_values);
}

TEST_CASE("SbclDifferentialTest - ConditionsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::conditions);
}

TEST_CASE("SbclDifferentialTest - RestartsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::restarts);
}

TEST_CASE("SbclDifferentialTest - ListSequencesAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::list_sequences);
}

TEST_CASE("SbclDifferentialTest - ListLibraryAgreesWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::list_library);
}

TEST_CASE("SbclDifferentialTest - CharactersAndStringsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::characters_and_strings);
}

TEST_CASE("SbclDifferentialTest - StringSequencesAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::string_sequences);
}

TEST_CASE("SbclDifferentialTest - VectorsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::vectors);
}

TEST_CASE("SbclDifferentialTest - PlacesAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::places);
}

TEST_CASE("SbclDifferentialTest - PlaceMacrosAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::place_macros);
}

TEST_CASE("SbclDifferentialTest - DestructiveSequencesAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::destructive_sequences);
}

TEST_CASE("SbclDifferentialTest - IntegerArithmeticAgreesWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::integer_arithmetic);
}

TEST_CASE("SbclDifferentialTest - BignumsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::bignums);
}

TEST_CASE("SbclDifferentialTest - RatiosAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::ratios);
}

TEST_CASE("SbclDifferentialTest - IntegerFunctionsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::integer_functions);
}

TEST_CASE("SbclDifferentialTest - FloatsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::floats);
}

TEST_CASE("SbclDifferentialTest - ValuePrinterAgreesWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::value_printer);
}

TEST_CASE("SbclDifferentialTest - FloatFunctionsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::float_functions);
}

TEST_CASE("SbclDifferentialTest - MapAndCoerceAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::map_and_coerce);
}

TEST_CASE("SbclDifferentialTest - StringStreamsAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::string_streams);
}

TEST_CASE("SbclDifferentialTest - IterationAgreeWithSbcl") {
    auto const version = find_sbcl_version();
    if (!version.has_value()) {
        SKIP("sbcl not found on PATH; corpus check skipped");
    }
    INFO("oracle: " << *version);
    check_against_sbcl(smd::cl::conformance::iteration);
}
