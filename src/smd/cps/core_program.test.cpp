// src/smd/cps/core_program.test.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/core_program.hpp>
#include <smd/cps/core_program.hpp> // test 2nd include OK

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/print.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cps/core_runtime.hpp>
#include <smd/cps/core_source.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <optional>
#include <string>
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
using smd::cps::core_program;
using smd::cps::cut;
using smd::cps::default_heap;
using smd::cps::heap_environment;
using smd::cps::malformed;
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

template <chain Chain, cut Cut>
struct encoding {
    template <class Tag>
    using program = core_program<Tag, Chain, Cut>;
};

} // namespace

TEST_CASE("CoreProgramTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CoreProgramTest - ProgramIsAnEmptySender") {
    using program = core_program<binds>;
    using environment = heap_environment<default_heap>;
    static_assert(std::is_empty_v<program>);
    static_assert(ex::sender<program>);
    static_assert(ex::sender_in<program, environment>);
    static_assert(
        std::same_as<ex::completion_signatures_of_t<program, environment>,
                     smd::cps::core_completions>);
    // The heap must be supplied.
    static_assert(ex::dependent_sender<program>);
    static_assert(!std::invocable<ex::sync_wait_t const &, program>);
    SUCCEED();
}

TEST_CASE("CoreProgramTest - ContinuationsAreReceivers") {
    using program = core_program<chooses, chain::loop, cut::signals>;
    using environment = heap_environment<default_heap>;
    using outer = smd::cps::outcome_receiver<environment>;
    using inner = smd::cps::core_continuation<program, outer, 0>;
    static_assert(ex::receiver_of<inner, smd::cps::core_completions>);
    static_assert(std::same_as<ex::env_of_t<inner>, environment>);
    SUCCEED();
}

TEMPLATE_TEST_CASE("CoreProgramTest - AgreesWithTheMachine", "",
                   (encoding<chain::loop, cut::suspensions>),
                   (encoding<chain::call, cut::suspensions>),
                   (encoding<chain::tail_call, cut::suspensions>),
                   (encoding<chain::loop, cut::signals>),
                   (encoding<chain::call, cut::signals>),
                   (encoding<chain::tail_call, cut::signals>)) {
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
    check(reads_before_a_write{});
    check(signals_in_order{});
    check(signals_before_the_call{});
    check(type_error{});
    check(unbound{});
    check(wrong_count{});
}

TEST_CASE("CoreProgramTest - ResultsAreTheOnesTheSourceSays") {
    static_assert(completes<core_program<binds>>() == fixnum(8));
    static_assert(completes<core_program<chooses_well>>() == fixnum(43));
    static_assert(completes<core_program<chooses_twice>>() == fixnum(7));
    static_assert(completes<core_program<reads_before_a_write>>() ==
                  fixnum(11));
    SUCCEED();
}

TEST_CASE("CoreProgramTest - ATypeErrorCompletesOnTheErrorChannel") {
    using program = core_program<type_error>;
    static_assert(completes<program>().is_error());

    default_heap heap;
    auto const sender =
        ex::write_env(program{}, heap_environment<default_heap>{&heap});
    CHECK_THROWS_AS(ex::sync_wait(sender), parse_error);

    // An algorithm sees it as any other sender's error.
    auto const recovered =
        ex::sync_wait(sender | ex::upon_error([](parse_error const &) {
                          return value{value_fixnum{-1}};
                      }));
    REQUIRE(recovered.has_value());
    CHECK(std::get<0>(*recovered) == value{value_fixnum{-1}});
}

TEST_CASE("CoreProgramTest - ProgramsComposeWithBemanAlgorithms") {
    default_heap heap;
    auto const both = ex::sync_wait(ex::write_env(
        ex::when_all(core_program<binds>{},
                     core_program<chooses_well, chain::tail_call>{}),
        heap_environment<default_heap>{&heap}));
    REQUIRE(both.has_value());
    CHECK(*both == std::tuple{value{value_fixnum{8}}, value{value_fixnum{43}}});
}

TEST_CASE("CoreProgramTest - ObjectsAreInTheHeapOfWhoeverRunsTheProgram") {
    constexpr auto printed = [](outcome const &how, auto const &heap,
                                auto const &symbols) {
        return smd::cl::eval::print_value(how.as_value(), heap, symbols, {},
                                          200)
            .value();
    };
    constexpr auto agrees = [=] {
        default_heap heap;
        auto const how = *run_core_program(core_program<makes_a_list>{}, heap);
        auto const report = evaluate_program(makes_a_list{}());
        auto const text = printed(report.how, report.store, report.symbols);
        // A copy, because a string made from an address in a static object is
        // not constant when undefined behavior is sanitized.
        auto const symbols = smd::cps::elaborated_of<makes_a_list>.symbols;
        return text.contains("\"two\"") && printed(how, heap, symbols) == text;
    };
    static_assert(agrees());
    CHECK(agrees());
}

TEST_CASE("CoreProgramTest - AFullHeapIsAnError") {
    constexpr auto overflows = [] {
        smd::cl::eval::heap<4, 512, 1, 128, 32> heap;
        return run_core_program(core_program<makes_a_list>{}, heap)->is_error();
    };
    static_assert(overflows());
    CHECK(overflows());
}

TEST_CASE("CoreProgramTest - MalformedSourceCanBeAnErrorCompletion") {
    using program = core_program<unfinished, chain::loop, cut::suspensions,
                                 malformed::complete>;
    static_assert(std::is_empty_v<program>);
    static_assert(same_outcome(completes<program>(), expected<unfinished>()));
    static_assert(completes<program>().as_error().where.line == 2);
    CHECK(same_outcome(completes<program>(), expected<unfinished>()));
}

TEST_CASE("CoreProgramTest - DiagnosesWhatItCannotCompile") {
    static_assert(smd::cps::diagnose_core_program<binds>().empty());
    static_assert(smd::cps::diagnose_core_program<unfinished>().starts_with(
        "line 2, column 8: "));
    static_assert(smd::cps::diagnose_core_program<has_a_loop>() ==
                  "the compiler does not support this form: block");
    SUCCEED();
}
