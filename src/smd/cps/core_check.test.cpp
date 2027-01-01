// src/smd/cps/core_check.test.cpp -*-C++-*- SPDX-License-Identifier: Apache-2.0
// WITH LLVM-exception

#include <smd/cps/core_check.hpp>
#include <smd/cps/core_check.hpp> // test 2nd include OK

#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cps/core_source.hpp>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>

using smd::cps::core_capacity;
using smd::cps::core_fault;
using smd::cps::core_problem;
using smd::cps::elaborated_program;

namespace {

/// What is wrong with the program @p source, as text.
constexpr auto diagnose(std::string_view source) -> std::string {
    auto const program = smd::cps::elaborate_source<core_capacity{}>(source);
    auto const problem = check_core(program);
    return problem ? describe(*problem) : std::string{};
}

/// A tree that no source text produces: one branch with @p count children.
constexpr auto check_branch(smd::cl::core::core_tag tag, int count)
    -> std::optional<core_problem> {
    elaborated_program<core_capacity{}> program;
    program.known = smd::cl::eval::install_builtins(program.symbols).value();
    auto &tree = program.tree;
    typename std::remove_reference_t<decltype(tree)>::child_list children;
    for (int i = 0; i != count; ++i) {
        children.push_back(tree.add_leaf(
            smd::cl::core::core_leaf{smd::cl::core::core_fixnum{i}}));
    }
    tree.set_root(tree.add_branch(tag, children));
    return check_core(program);
}

} // namespace

TEST_CASE("CoreCheckTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CoreCheckTest - AcceptsTheSubset") {
    static_assert(diagnose("(let ((x 1)) (if x (+ x 2) (car x)))").empty());
    CHECK(diagnose("(let* ((x 1) (y x)) (progn x (list y)))").empty());
    CHECK(diagnose("'(1 \"two\" (#\\3 . four))").empty());
}

TEST_CASE("CoreCheckTest - WhatSignalsWhenItRunsIsNotWrong") {
    CHECK(diagnose("nowhere").empty());
    CHECK(diagnose("(no-such-function 1)").empty());
    CHECK(diagnose("((lambda (x) x))").empty());
}

TEST_CASE("CoreCheckTest - ReportsTheFormThatIsNotSupported") {
    static_assert(diagnose("(block a 1)") ==
                  "the compiler does not support this form: block");
    CHECK(diagnose("(+ 1 (car (block a 1)))") ==
          "the compiler does not support this form: block");
}

TEST_CASE("CoreCheckTest - ReportsTheFirstInTheOrderOfEvaluation") {
    std::string const block = diagnose("(block a 1)");
    std::string const assignment = diagnose("(let ((x 1)) (setq x 2))");
    REQUIRE_FALSE(assignment.empty());
    REQUIRE(block != assignment);
    CHECK(diagnose("(let ((x 1)) (+ (block a 1) (setq x 2)))") == block);
    CHECK(diagnose("(let ((x 1)) (+ (setq x 2) (block a 1)))") == assignment);
    // The argument of a `lambda` applied in place comes before its body.
    CHECK(diagnose("((lambda (x) (setq x 2)) (block a 1))") == block);
}

TEST_CASE("CoreCheckTest - ReportsWhatDoesNotRead") {
    auto const program =
        smd::cps::elaborate_source<core_capacity{}>("(+ 1 (car");
    auto const problem = check_core(program);
    REQUIRE(problem);
    CHECK(problem->fault == core_fault::unreadable);
    CHECK(problem->node == -1);
}

TEST_CASE("CoreCheckTest - ReportsATreeThatIsNotWellFormed") {
    using namespace smd::cl::core;
    static_assert(check_branch(core_tag{core_if{}}, 1)->fault ==
                  core_fault::malformed);
    CHECK_FALSE(check_branch(core_tag{core_if{}}, 2));
    CHECK_FALSE(check_branch(core_tag{core_if{}}, 3));
    CHECK(check_branch(core_tag{core_if{}}, 4)->fault == core_fault::malformed);
    CHECK_FALSE(check_branch(core_tag{core_cons{}}, 2));
    CHECK(check_branch(core_tag{core_cons{}}, 1)->fault ==
          core_fault::malformed);
    CHECK(check_branch(core_tag{core_invoke{}}, 0)->fault ==
          core_fault::malformed);
    CHECK(check_core(elaborated_program<core_capacity{}>{})->fault ==
          core_fault::malformed);
}
