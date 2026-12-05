// src/smd/cl/macroexpand/macro_lambda.test.cpp                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <smd/cl/macroexpand/macro_lambda.hpp>
#include <smd/cl/macroexpand/macro_lambda.hpp> // test 2nd include OK

#include <smd/cl/printer/prin1.hpp>
#include <smd/cl/reader/read.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string_view>

namespace {
using table = smd::cl::symbol::symbol_table<int, int, int, 96, 768>;
using tree = smd::cl::reader::datum_tree<128, 16>;

/// The printed source of the expansion function, or "error".
constexpr auto translated(std::string_view definition, std::string_view expect)
    -> bool {
    table symbols;
    auto const input = smd::cl::reader::read<64, 16>(definition, symbols);
    if (!input.has_value()) {
        return false;
    }
    auto const made =
        smd::cl::macroexpand::macro_function<tree>(input.value(), symbols);
    if (!made.has_value()) {
        return expect == "error";
    }
    auto const &function = made.value().function;
    if (!function.is_children_before_parent() ||
        symbols.name(made.value().name) != "M") {
        return false;
    }
    auto const text = smd::cl::printer::prin1(function, symbols);
    return text.has_value() &&
           std::string_view{text.value().begin(), text.value().end()} == expect;
}
} // namespace

TEST_CASE("MacroLambdaTest - HeaderIsIdempotent") { REQUIRE(true); }

// Uninterned helper variables print by name; the printer has no #: prefix.
static_assert(translated(
    "(defmacro m () 7)",
    "(FUNCTION (LAMBDA (FORM ENVIRONMENT) (APPLY (FUNCTION (LAMBDA NIL 7)) "
    "(CDR FORM))))"));
static_assert(translated(
    "(defmacro m (a &body b) a)",
    "(FUNCTION (LAMBDA (FORM ENVIRONMENT) (APPLY (FUNCTION (LAMBDA (A &REST "
    "B) A)) (CDR FORM))))"));
static_assert(translated(
    "(defmacro m ((a b) &optional (c (+ a b))) c)",
    "(FUNCTION (LAMBDA (FORM ENVIRONMENT) (APPLY (FUNCTION (LAMBDA "
    "(DESTRUCTURE &REST REST) (APPLY (FUNCTION (LAMBDA (A B) (APPLY "
    "(FUNCTION (LAMBDA (&OPTIONAL (C (+ A B))) C)) REST))) DESTRUCTURE))) "
    "(CDR FORM))))"));
static_assert(translated(
    "(defmacro m (&whole w x &environment e) x)",
    "(FUNCTION (LAMBDA (FORM ENVIRONMENT) (FUNCALL (FUNCTION (LAMBDA (E) "
    "(FUNCALL (FUNCTION (LAMBDA (W) (APPLY (FUNCTION (LAMBDA (X) X)) (CDR "
    "FORM)))) FORM))) ENVIRONMENT)))"));
static_assert(translated(
    "(defmacro m (a . r) r)",
    "(FUNCTION (LAMBDA (FORM ENVIRONMENT) (APPLY (FUNCTION (LAMBDA (A &REST "
    "R) R)) (CDR FORM))))"));
static_assert(translated(
    "(defmacro m (&rest (a) &aux (b a)) b)",
    "(FUNCTION (LAMBDA (FORM ENVIRONMENT) (APPLY (FUNCTION (LAMBDA (&REST "
    "DESTRUCTURE) (APPLY (FUNCTION (LAMBDA (A) (APPLY (FUNCTION (LAMBDA "
    "(&REST REST &AUX (B A)) B)) DESTRUCTURE))) DESTRUCTURE))) (CDR "
    "FORM))))"));
TEST_CASE("MacroLambdaTest - PatternsBecomeOrdinaryLambdaLists") {
    CHECK(translated("(defmacro m () 7)",
                     "(FUNCTION (LAMBDA (FORM ENVIRONMENT) (APPLY (FUNCTION "
                     "(LAMBDA NIL 7)) (CDR FORM))))"));
    CHECK(translated(
        "(defmacro m ((a b) &optional (c (+ a b))) c)",
        "(FUNCTION (LAMBDA (FORM ENVIRONMENT) (APPLY (FUNCTION (LAMBDA "
        "(DESTRUCTURE &REST REST) (APPLY (FUNCTION (LAMBDA (A B) (APPLY "
        "(FUNCTION (LAMBDA (&OPTIONAL (C (+ A B))) C)) REST))) DESTRUCTURE))) "
        "(CDR FORM))))"));
}

static_assert(translated("(defmacro m (a &whole w) a)", "error"));
static_assert(translated("(defmacro m ((&environment e)) e)", "error"));
static_assert(translated("(defmacro m (&environment e &environment f) e)",
                         "error"));
static_assert(translated("(defmacro m (&key ((:k (a b)))) a)", "error"));
static_assert(translated("(defmacro 7 () 1)", "error"));
static_assert(translated("(defmacro m)", "error"));
static_assert(translated("(defmacro m x x)", "error"));
TEST_CASE("MacroLambdaTest - Diagnostics") {
    CHECK(translated("(defmacro m (a &whole w) a)", "error"));
    CHECK(translated("(defmacro m ((&environment e)) e)", "error"));
    CHECK(translated("(defmacro m (&key ((:k (a b)))) a)", "error"));
    CHECK(translated("(defmacro m)", "error"));
}

namespace {
constexpr auto fresh_storage_exhaustion_is_diagnosed() -> bool {
    using small = smd::cl::symbol::symbol_table<int, int, int, 12, 96>;
    small symbols;
    auto const input = smd::cl::reader::read<64, 16>(
        "(defmacro m ((a) (b) (c)) a)", symbols);
    return input.has_value() &&
           !smd::cl::macroexpand::macro_function<tree>(input.value(), symbols)
                .has_value();
}
} // namespace
static_assert(fresh_storage_exhaustion_is_diagnosed());
TEST_CASE("MacroLambdaTest - FreshSymbolStorage") {
    CHECK(fresh_storage_exhaustion_is_diagnosed());
}
