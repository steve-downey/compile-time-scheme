// src/smd/cps/run_form.cpp                                           -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// As run_core.cpp, for a program compiled by way of its continuation-passing
// form, with each encoding of it. The build checks that nothing of the front
// end, the form or the code is in this executable.

#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cps/cps_program.hpp>

#include <beman/execution/execution.hpp>

#include <tuple>

struct conditional {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 6)) (+ (if (evenp x) (* x 6) (car x))"
               "                (length \"abcdef\")))";
    }
};

struct type_error {
    static constexpr auto operator()() -> char const * { return "(+ 1 'a)"; }
};

using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;
using smd::cps::chain;
using smd::cps::cps_program;
using smd::cps::cut;
using smd::cps::entering;

/// Runs @p program, and gives -1 if it fails.
auto run(auto program) -> value {
    namespace ex = beman::execution;
    smd::cps::default_heap heap;
    auto const result = ex::sync_wait(
        ex::write_env(
            program,
            smd::cps::heap_environment<smd::cps::default_heap>{&heap}) |
        ex::upon_error([](smd::cl::foundation::parse_error) noexcept {
            return value{value_fixnum{-1}};
        }));
    return std::get<0>(result.value());
}

template <entering Entering, chain Chain>
auto runs_as_expected() -> bool {
    return run(cps_program<conditional, Entering, Chain, cut::signals>{}) ==
               value{value_fixnum{42}} &&
           run(cps_program<type_error, Entering, Chain, cut::signals>{}) ==
               value{value_fixnum{-1}};
}

int main() {
    return runs_as_expected<entering::indexed, chain::loop>() &&
                   runs_as_expected<entering::indexed, chain::tail_call>() &&
                   runs_as_expected<entering::erased, chain::loop>() &&
                   runs_as_expected<entering::erased, chain::tail_call>()
               ? 0
               : 1;
}
