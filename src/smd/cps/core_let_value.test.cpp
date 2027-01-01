// src/smd/cps/core_let_value.test.cpp                                 -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/core_let_value.hpp>
#include <smd/cps/core_let_value.hpp> // test 2nd include OK

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cps/core_program.hpp>
#include <smd/cps/core_runtime.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <optional>

namespace ex = beman::execution;

using smd::cl::eval::outcome;
using smd::cps::core_program;
using smd::cps::default_heap;
using smd::cps::let_value_program;

namespace {

struct adds {
    static constexpr auto operator()() -> char const * {
        return "(+ (* 2 5) (- 10 -3))";
    }
};

struct chooses {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 4)) (+ (if (evenp x) (* x 10) (car x))"
               "                (if (> x 9) 1 (if nil 2 3))))";
    }
};

struct one_arm {
    static constexpr auto operator()() -> char const * {
        return "(null (progn 1 (if nil 2)))";
    }
};

struct type_error {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 'a)) (+ 1 x))";
    }
};

using environment = smd::cps::heap_environment<default_heap>;
using receiver = smd::cps::outcome_receiver<environment>;

/// Runs @p Tag in both encodings and on the machine. There is no
/// compile-time twin, because Beman's algorithms are not constexpr.
template <class Tag>
auto check() -> void {
    default_heap heap;
    std::optional<outcome> result;
    auto operation = ex::connect(let_value_program<Tag>(heap),
                                 receiver{&result, environment{&heap}});
    ex::start(operation);

    INFO(Tag{}());
    REQUIRE(result.has_value());
    CHECK(*result == smd::cl::conformance::evaluate_program(Tag{}()).how);
    default_heap other;
    CHECK(result == run_core_program(core_program<Tag>{}, other));

    // The continuation is in the type of the operation, once for each term.
    using flat = decltype(core_program<Tag>{}.connect(
        receiver{&result, environment{&heap}}));
    CHECK(sizeof(operation) > 4 * sizeof(flat));
}

} // namespace

TEST_CASE("CoreLetValueTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CoreLetValueTest - AgreesWithTheOtherEncodingAndTheMachine") {
    check<adds>();
    check<chooses>();
    check<one_arm>();
    check<type_error>();
}
