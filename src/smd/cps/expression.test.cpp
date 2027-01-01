// src/smd/cps/expression.test.cpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/expression.hpp>
#include <smd/cps/expression.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <string_view>

using smd::cps::count_nodes;
using smd::cps::expression;
using smd::cps::literal_term;
using smd::cps::operation;
using smd::cps::parse_expression;
using smd::cps::perform_form;
using smd::cps::variable_term;

namespace {

constexpr auto pair(int lhs, int rhs) -> expression<16>::child_list {
    expression<16>::child_list children;
    children.push_back(lhs);
    children.push_back(rhs);
    return children;
}

constexpr auto nested_tree() -> expression<16> {
    expression<16> tree;
    int const x = tree.add_leaf(variable_term{});
    int const one = tree.add_leaf(literal_term{-1});
    int const inner = tree.add_branch(operation::subtract, pair(x, one));
    int const two = tree.add_leaf(literal_term{2});
    tree.set_root(tree.add_branch(operation::multiply, pair(inner, two)));
    return tree;
}

// The control for the symbol check looks in this executable for the functions
// of the parser, to show that the check's pattern finds them in a binary that
// parses at runtime. An optimizing build can inline the parser whole into the
// tests, so the address of one function is kept, and that function is then
// emitted whatever was inlined.
[[gnu::used]] constinit auto *const kept_parser = &parse_expression<16>;

constexpr auto parses_to_nested_tree(std::string_view source) -> bool {
    auto const parsed = parse_expression<16>(source);
    return parsed.has_value() && parsed.value() == nested_tree();
}

constexpr auto performs_x(std::string_view source) -> bool {
    expression<2>::child_list operand;
    expression<2> tree;
    operand.push_back(tree.add_leaf(variable_term{}));
    tree.set_root(tree.add_branch(perform_form{}, operand));
    auto const parsed = parse_expression<2>(source);
    return parsed.has_value() && parsed.value() == tree;
}

constexpr auto fails_with(std::string_view source, int line, int column,
                          std::string_view message) -> bool {
    auto const parsed = parse_expression<3>(source);
    return !parsed.has_value() && parsed.error().where.line == line &&
           parsed.error().where.column == column &&
           parsed.error().message == message;
}

} // namespace

TEST_CASE("ExpressionTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("ExpressionTest - ParsesNestedForms") {
    static_assert(parses_to_nested_tree("(* (- x -1) 2)"));
    static_assert(parses_to_nested_tree(" ( *\n(- x\t-1)2 ) "));

    CHECK(parses_to_nested_tree("(* (- x -1) 2)"));
    CHECK(parses_to_nested_tree(" ( *\n(- x\t-1)2 ) "));
}

TEST_CASE("ExpressionTest - ParsesTheSeriousOperator") {
    static_assert(performs_x("(! x)"));
    CHECK(performs_x("(! x)"));
}

TEST_CASE("ExpressionTest - CountsNodesWithoutParsing") {
    static_assert(count_nodes("(* (- x -1) 2)") == 5);
    static_assert(count_nodes(" ( !\n12)") == 2);
    static_assert(count_nodes("") == 0);
    CHECK(count_nodes("(* (- x -1) 2)") == 5);
    CHECK(count_nodes(" ( !\n12)") == 2);
    CHECK(count_nodes("") == 0);
}

TEST_CASE("ExpressionTest - ReportsTheFirstErrorAndItsPosition") {
    static_assert(fails_with("", 1, 1, "expected an expression"));
    static_assert(fails_with("(+ 1", 1, 5, "missing closing parenthesis"));
    static_assert(fails_with("(+ 1\n  y)", 2, 3,
                             "expected x or an integer that fits in int"));

    CHECK(fails_with("", 1, 1, "expected an expression"));
    CHECK(fails_with("(+ 1", 1, 5, "missing closing parenthesis"));
    CHECK(fails_with(")", 1, 1, "unmatched closing parenthesis"));
    CHECK(fails_with("()", 1, 2, "expected an operator: +, -, * or !"));
    CHECK(fails_with("(/ 1 2)", 1, 2, "expected an operator: +, -, * or !"));
    CHECK(fails_with("(", 1, 2, "missing closing parenthesis"));
    CHECK(fails_with("((+ 1 2) + 3)", 1, 2,
                     "expected an operator: +, -, * or !"));
    CHECK(fails_with("(!)", 1, 3, "! takes one operand"));
    CHECK(fails_with("(! 1 2)", 1, 6, "! takes one operand"));
    CHECK(fails_with("(+ 1)", 1, 5, "an operator takes two operands"));
    CHECK(fails_with("(+ 1 2 3)", 1, 8, "an operator takes two operands"));
    CHECK(fails_with("1 2", 1, 3, "unexpected text after the expression"));
    CHECK(fails_with("(+ 1\n  y)", 2, 3,
                     "expected x or an integer that fits in int"));
    CHECK(fails_with("99999999999", 1, 1,
                     "expected x or an integer that fits in int"));
    CHECK(fails_with("(+ 1 (+ 1 2))", 1, 12, "expression has too many nodes"));
}
