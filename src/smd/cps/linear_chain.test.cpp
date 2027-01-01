// src/smd/cps/linear_chain.test.cpp                                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// A straight line of five thousand serious terms, at the compiler's default
// limits. It is a file of its own because it takes far longer to compile than
// the rest of the tests.

#include <smd/cps/linear_program.hpp>
#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <meta>
#include <string>

namespace {

using smd::cps::chain;
using smd::cps::linear_program;
using smd::cps::run_program;

/// `(! (! ... 7))`, with @p Terms serious terms.
template <int Terms>
consteval auto nested_performs_text() -> char const * {
    std::string const opening = "(! ";
    std::string text;
    text.reserve(static_cast<std::size_t>(4 * Terms + 1));
    for (int term = 0; term != Terms; ++term) {
        text += opening;
    }
    text += '7';
    text.append(static_cast<std::size_t>(Terms), ')');
    return std::define_static_string(text);
}

/// The text is a constant of its own, so that building it does not count
/// against the constant evaluation that parses it.
template <int Terms>
constexpr char const *nested_performs_source = nested_performs_text<Terms>();

template <int Terms>
struct nested_performs {
    static constexpr auto operator()() -> char const * {
        return nested_performs_source<Terms>;
    }
};

/// Records how deep the stack is when the program completes.
struct depth_receiver {
    using receiver_concept = beman::execution::receiver_tag;

    int *result;
    std::uintptr_t *frame;

    auto set_value(int value) && noexcept -> void {
        *result = value;
        *frame = reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0));
    }
};

/// Runs @p Program and returns the bytes of stack between here and its
/// completion, or -1 if the result is wrong.
template <class Program>
auto stack_used() -> std::intptr_t {
    int result = 0;
    std::uintptr_t deepest = 0;
    auto operation = Program{}.connect(depth_receiver{&result, &deepest});
    operation.start();
    auto const here =
        reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0));
    return result == 7 ? static_cast<std::intptr_t>(here - deepest) : -1;
}

} // namespace

TEST_CASE("LinearChainTest - FiveThousandTermsRunInAConstantExpression") {
    using program = linear_program<nested_performs<5000>, chain::loop>;
    static_assert(run_program(program{}) == 7);
    CHECK(run_program(program{}) == 7);
}

TEST_CASE("LinearChainTest - StackDoesNotGrowWithTheProgram") {
    // A chain of calls keeps at least a return address for each term. The
    // exact depth depends on what the optimizer inlined.
    //
    // Without optimization a tail call is made only where it is required,
    // which is the case this test is for, and there the chain has five
    // thousand terms. An optimizing build inlines the tail calls into one
    // function. At five thousand terms that took 6.4 GB to compile, and with
    // debug information the compiler had passed 9 GB when it was stopped, so
    // there the chain is shorter.
#ifdef __OPTIMIZE__
    constexpr int terms = 500;
#else
    constexpr int terms = 5000;
#endif
    constexpr auto one_address_each =
        static_cast<std::intptr_t>(terms * sizeof(void *));

    using by_loop = linear_program<nested_performs<terms>, chain::loop>;
    auto const loop = stack_used<by_loop>();
    CHECK(loop >= 0);
    CHECK(loop < one_address_each / 2);

    using by_tail = linear_program<nested_performs<terms>, chain::tail_call>;
    auto const tail = stack_used<by_tail>();
    CHECK(tail >= 0);
    CHECK(tail < one_address_each / 2);
}
