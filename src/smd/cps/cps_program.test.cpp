// src/smd/cps/cps_program.test.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/cps_program.hpp>
#include <smd/cps/cps_program.hpp> // test 2nd include OK

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cps/core_runtime.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <optional>
#include <string_view>
#include <tuple>
#include <type_traits>

namespace ex = beman::execution;

using smd::cl::conformance::evaluate_program;
using smd::cl::eval::outcome;
using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;
using smd::cl::foundation::parse_error;
using smd::cps::chain;
using smd::cps::cps_program;
using smd::cps::cut;
using smd::cps::default_heap;
using smd::cps::entering;
using smd::cps::heap_environment;
using smd::cps::run_core_program;
using smd::cps::same_outcome;

namespace {

struct binds {
    static constexpr auto operator()() -> char const * {
        return "(let* ((x 3) (y (* x x)) (x 1)) (let ((x y) (y x)) (- x y)))";
    }
};

struct chooses {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 4)) (+ (if (evenp x) (* x 10) (car x))"
               "                (if (> x 9) 1 (if nil 2)) ))";
    }
};

struct chooses_well {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 4)) (+ (if (evenp x) (* x 10) (car x))"
               "                (if (> x 9) 1 (if nil 2 3))))";
    }
};

/// The test is itself a conditional, with an arm that signals.
struct chooses_twice {
    static constexpr auto operator()() -> char const * {
        return "(if (if (consp 1) (car 1) (null nil)) (progn 1 (1+ 6)) (/ 1 "
               "0))";
    }
};

/// Gives 11 if `(car c)` is read before `rplaca` changes it, and 20 after.
struct reads_before_a_write {
    static constexpr auto operator()() -> char const * {
        return "(let ((c (cons 1 2))) (+ (car c) (car (rplaca c 10))))";
    }
};

/// The first of the two signals is the one that counts.
struct signals_in_order {
    static constexpr auto operator()() -> char const * {
        return "(+ (car 1) (no-such-function))";
    }
};

/// The arguments are evaluated before the call is found to be impossible.
struct signals_before_the_call {
    static constexpr auto operator()() -> char const * {
        return "(no-such-function (/ 1 0))";
    }
};

struct type_error {
    static constexpr auto operator()() -> char const * { return "(+ 1 'a)"; }
};

struct unbound {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 1)) (+ x nowhere))";
    }
};

struct wrong_count {
    static constexpr auto operator()() -> char const * {
        return "((lambda (x y) (+ x y)) 1)";
    }
};

/// Joins, one inside another, one of them the test of a conditional.
struct joins_often {
    static constexpr auto operator()() -> char const * {
        return "(if (if (car nil) (1+ 1) (null nil))"
               "    (+ (if (car nil) (1+ 2) (if (null 1) (1+ 3) (1+ 4))) 6)"
               "    (1+ 5))";
    }
};

struct makes_a_list {
    static constexpr auto operator()() -> char const * {
        return "(list 1 \"two\" #\\3 'four 5/6 -7.5 100000000000000000000)";
    }
};

struct unfinished {
    static constexpr auto operator()() -> char const * {
        return "(+ 1\n   (car";
    }
};

struct has_a_loop {
    static constexpr auto operator()() -> char const * {
        return "(block a (return-from a 1))";
    }
};

/// Runs a program in a heap of its own.
template <class Program>
constexpr auto completes() -> outcome {
    default_heap heap;
    return *run_core_program(Program{}, heap);
}

/// Runs the program of @p Tag on the machine.
template <class Tag>
constexpr auto expected() -> outcome {
    return evaluate_program(Tag{}()).how;
}

constexpr auto fixnum(int n) -> outcome {
    return outcome{value{value_fixnum{n}}};
}

template <entering Entering, chain Chain, cut Cut>
struct encoding {
    template <class Tag>
    using program = cps_program<Tag, Entering, Chain, Cut>;
};

} // namespace

TEST_CASE("CpsProgramTest - HeaderIsIdempotent") { REQUIRE(true); }

TEMPLATE_TEST_CASE("CpsProgramTest - ProgramIsAnEmptySender", "",
                   (encoding<entering::indexed, chain::loop, cut::signals>),
                   (encoding<entering::erased, chain::loop, cut::signals>)) {
    using program = typename TestType::template program<binds>;
    using environment = heap_environment<default_heap>;
    static_assert(std::is_empty_v<program>);
    static_assert(ex::sender_in<program, environment>);
    static_assert(
        std::same_as<ex::completion_signatures_of_t<program, environment>,
                     smd::cps::core_completions>);
    // The heap must be supplied.
    static_assert(ex::dependent_sender<program>);
    static_assert(!std::invocable<ex::sync_wait_t const &, program>);
    SUCCEED();
}

TEST_CASE("CpsProgramTest - ASeriousTermAndItsContinuationFitTogether") {
    using program =
        cps_program<chooses, entering::erased, chain::loop, cut::signals>;
    using environment = heap_environment<default_heap>;
    using outer = smd::cps::outcome_receiver<environment>;
    using inner = smd::cps::cps_continuation_receiver<program, outer, 1>;
    static_assert(ex::sender_in<smd::cps::builtin_call, environment>);
    static_assert(
        ex::receiver_of<inner, ex::completion_signatures_of_t<
                                   smd::cps::builtin_call, environment>>);
    static_assert(std::same_as<ex::env_of_t<inner>, environment>);
    SUCCEED();
}

TEMPLATE_TEST_CASE(
    "CpsProgramTest - AgreesWithTheMachine", "",
    (encoding<entering::indexed, chain::loop, cut::suspensions>),
    (encoding<entering::indexed, chain::loop, cut::signals>),
    (encoding<entering::indexed, chain::tail_call, cut::suspensions>),
    (encoding<entering::indexed, chain::tail_call, cut::signals>),
    (encoding<entering::erased, chain::loop, cut::suspensions>),
    (encoding<entering::erased, chain::loop, cut::signals>),
    (encoding<entering::erased, chain::tail_call, cut::suspensions>),
    (encoding<entering::erased, chain::tail_call, cut::signals>)) {
    auto const check = []<class Tag>(Tag) {
        using program = typename TestType::template program<Tag>;
        static_assert(same_outcome(completes<program>(), expected<Tag>()));
        INFO(Tag{}());
        CHECK(same_outcome(completes<program>(), expected<Tag>()));
    };
    check(binds{});
    check(chooses{});
    check(chooses_well{});
    check(chooses_twice{});
    check(joins_often{});
    check(reads_before_a_write{});
    check(signals_in_order{});
    check(signals_before_the_call{});
    check(type_error{});
    check(unbound{});
    check(wrong_count{});
    static_assert(
        completes<typename TestType::template program<chooses_well>>() ==
        fixnum(43));
    static_assert(
        completes<typename TestType::template program<joins_often>>() ==
        fixnum(11));
}

TEMPLATE_TEST_CASE(
    "CpsProgramTest - CompletesOnTheErrorChannel", "",
    (encoding<entering::indexed, chain::loop, cut::signals>),
    (encoding<entering::erased, chain::loop, cut::signals>),
    (encoding<entering::erased, chain::tail_call, cut::signals>)) {
    default_heap heap;
    auto const sender =
        ex::write_env(typename TestType::template program<type_error>{},
                      heap_environment<default_heap>{&heap});
    CHECK_THROWS_AS(ex::sync_wait(sender), parse_error);
}

TEST_CASE("CpsProgramTest - ProgramsComposeWithBemanAlgorithms") {
    default_heap heap;
    auto const both = ex::sync_wait(ex::write_env(
        ex::when_all(
            cps_program<binds, entering::indexed, chain::loop, cut::signals>{},
            cps_program<chooses_well, entering::erased, chain::tail_call,
                        cut::signals>{}),
        heap_environment<default_heap>{&heap}));
    REQUIRE(both.has_value());
    CHECK(*both == std::tuple{value{value_fixnum{8}}, value{value_fixnum{43}}});
}

TEMPLATE_TEST_CASE("CpsProgramTest - AFullHeapIsAnError", "",
                   (encoding<entering::indexed, chain::loop, cut::signals>),
                   (encoding<entering::erased, chain::loop, cut::signals>)) {
    constexpr auto overflows = [] {
        smd::cl::eval::heap<4, 512, 1, 128, 32> heap;
        return run_core_program(
                   typename TestType::template program<makes_a_list>{}, heap)
            ->is_error();
    };
    static_assert(overflows());
    CHECK(overflows());
}

TEST_CASE("CpsProgramTest - DiagnosesWhatItCannotCompile") {
    static_assert(smd::cps::diagnose_cps_program<binds>().empty());
    static_assert(smd::cps::diagnose_cps_program<unfinished>().starts_with(
        "line 2, column 8: "));
    static_assert(smd::cps::diagnose_cps_program<has_a_loop>() ==
                  "the compiler does not support this form: block");
    SUCCEED();
}
