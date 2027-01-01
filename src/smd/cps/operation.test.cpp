// src/smd/cps/operation.test.cpp                                     -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/operation.hpp>
#include <smd/cps/operation.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

using smd::cps::apply_operation;
using smd::cps::operation;

TEST_CASE("OperationTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("OperationTest - AppliesOperandsInOrder") {
    static_assert(apply_operation(operation::add, 7, 3) == 10);
    static_assert(apply_operation(operation::subtract, 7, 3) == 4);
    static_assert(apply_operation(operation::multiply, 7, 3) == 21);

    CHECK(apply_operation(operation::add, 7, 3) == 10);
    CHECK(apply_operation(operation::subtract, 7, 3) == 4);
    CHECK(apply_operation(operation::multiply, 7, 3) == 21);
}
