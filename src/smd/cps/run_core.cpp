// src/smd/cps/run_core.cpp                                            -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// An executable that uses a compiled Common Lisp program and nothing else of
// the compiler. The build checks that no part of the front end or of the
// compiler is in it, and that neither is the source text below.

#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cps/core_program.hpp>
#include <smd/cps/core_runtime.hpp>

#include <beman/execution/execution.hpp>

#include <tuple>

struct conditional {
    static constexpr auto operator()() -> char const * {
        return "(let ((x 6)) (if (evenp x) (* x 7) (car x)))";
    }
};

struct type_error {
    static constexpr auto operator()() -> char const * { return "(+ 1 'a)"; }
};

using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;
using smd::cps::chain;
using smd::cps::core_program;
using smd::cps::cut;

int main() {
    namespace ex = beman::execution;
    smd::cps::default_heap heap;
    smd::cps::heap_environment<smd::cps::default_heap> const environment{&heap};

    auto const result = ex::sync_wait(ex::write_env(
        core_program<conditional, chain::tail_call, cut::signals>{},
        environment));
    auto const recovered = ex::sync_wait(
        ex::write_env(core_program<type_error>{}, environment) |
        ex::upon_error([](smd::cl::foundation::parse_error) noexcept {
            return value{value_fixnum{-1}};
        }));
    return result && std::get<0>(*result) == value{value_fixnum{42}} &&
                   recovered &&
                   std::get<0>(*recovered) == value{value_fixnum{-1}}
               ? 0
               : 1;
}
