// src/smd/cl/macroexpand/datum_value.test.cpp                     -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <smd/cl/macroexpand/datum_value.hpp>
#include <smd/cl/macroexpand/datum_value.hpp> // test 2nd include OK

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/printer/prin1.hpp>
#include <smd/cl/reader/read.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string_view>
#include <variant>

namespace {
using table = smd::cl::eval::symbol_table<384, 3072>;
using store = smd::cl::eval::heap<64, 64, 4>;
using tree = smd::cl::reader::datum_tree<64, 16>;
using smd::cl::eval::standard_symbols;

/// Reads @p source, reflects it into a heap, reifies it and prints it.
constexpr auto round_trip(std::string_view source, std::string_view expect)
    -> bool {
    table symbols;
    store objects;
    auto const known = smd::cl::eval::install_builtins(symbols);
    auto const input = smd::cl::reader::read<64, 16>(source, symbols);
    if (!known.has_value() || !input.has_value()) {
        return false;
    }
    auto const object = smd::cl::macroexpand::to_value(input.value(), objects,
                                                       symbols, known.value());
    if (!object.has_value()) {
        return expect == "error";
    }
    auto const back = smd::cl::macroexpand::to_datum<tree>(
        object.value(), objects, symbols, known.value());
    if (!back.has_value()) {
        return expect == "error";
    }
    auto const text = smd::cl::printer::prin1(back.value(), symbols);
    return back.value().is_children_before_parent() && text.has_value() &&
           std::string_view{text.value().begin(), text.value().end()} == expect;
}
} // namespace

TEST_CASE("DatumValueTest - HeaderIsIdempotent") { REQUIRE(true); }

static_assert(round_trip("(a (b . 7) \"s\" #\\c :k)",
                         "(A (B . 7) \"s\" #\\c :K)"));
static_assert(round_trip("'(x #'f)", "(QUOTE (X (FUNCTION F)))"));
static_assert(round_trip("(1 . (2 3))", "(1 2 3)"));
static_assert(round_trip("()", "NIL"));
static_assert(round_trip("#(1 2)", "#(1 2)"));
static_assert(round_trip("(a #(b #()) \"s\")", "(A #(B #()) \"s\")"));
static_assert(round_trip("(1.5 -0.0 2.5d0 0.1)",
                         "(1.5E0 -0.0E0 2.5D0 1.0E-1)"));
TEST_CASE("DatumValueTest - RoundTrip") {
    CHECK(round_trip("(a (b . 7) \"s\" #\\c :k)", "(A (B . 7) \"s\" #\\c :K)"));
    CHECK(round_trip("'(x #'f)", "(QUOTE (X (FUNCTION F)))"));
    CHECK(round_trip("#(1 2)", "#(1 2)"));
    CHECK(round_trip("(a #(b #()) \"s\")", "(A #(B #()) \"s\")"));
}

namespace {
constexpr auto reflected_subtree_is_the_root_only() -> bool {
    table symbols;
    smd::cl::eval::heap<64, 10, 4> objects;
    auto const known = smd::cl::eval::install_builtins(symbols).value();
    auto input =
        smd::cl::reader::read<64, 16>("((a b) \"long\")", symbols).value();
    input.set_root(input.branch(input.root()).children[0]);
    auto const object =
        smd::cl::macroexpand::to_value(input, objects, symbols, known);
    // Two cells for (A B) and no string characters for the unreached "long":
    // the ten-character pool still has room for ten.
    return object.has_value() &&
           objects.make_string("0123456789").has_value() &&
           std::ranges::distance(objects.list(object.value())) == 2;
}

constexpr auto unrepresentable_objects_are_diagnosed() -> bool {
    table symbols;
    store objects;
    auto const known = smd::cl::eval::install_builtins(symbols).value();
    auto const function = smd::cl::eval::value{smd::cl::eval::value_function{
        smd::cl::eval::function_binding{smd::cl::eval::builtin_op::car}}};
    auto const cell =
        objects
            .cons(smd::cl::eval::value{smd::cl::eval::value_fixnum{1}},
                  smd::cl::eval::nil_value(known))
            .value();
    // A circular cdr chain is wider than any list the tree can hold.
    objects.set_cdr(smd::cl::eval::as_cons(cell), cell);
    using narrow = smd::cl::reader::datum_tree<3, 4>;
    auto const wide =
        objects
            .cons(smd::cl::eval::value{smd::cl::eval::value_fixnum{1}},
                  smd::cl::eval::nil_value(known))
            .value();
    auto const nested =
        objects.cons(wide, smd::cl::eval::nil_value(known)).value();
    auto const deeper = objects.cons(nested, smd::cl::eval::nil_value(known));
    return !smd::cl::macroexpand::to_datum<tree>(function, objects, symbols,
                                                 known)
                .has_value() &&
           !smd::cl::macroexpand::to_datum<tree>(cell, objects, symbols, known)
                .has_value() &&
           smd::cl::macroexpand::to_datum<narrow>(nested, objects, symbols,
                                                  known)
               .has_value() &&
           !smd::cl::macroexpand::to_datum<narrow>(deeper.value(), objects,
                                                   symbols, known)
                .has_value();
}
} // namespace
static_assert(reflected_subtree_is_the_root_only());
static_assert(unrepresentable_objects_are_diagnosed());
TEST_CASE("DatumValueTest - SubtreesAndDiagnostics") {
    CHECK(reflected_subtree_is_the_root_only());
    CHECK(unrepresentable_objects_are_diagnosed());
}
