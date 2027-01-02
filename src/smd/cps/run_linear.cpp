// src/smd/cps/run_linear.cpp                                         -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The same as run_compiled.cpp, for the linear encoding. The build also
// checks that the source text below is not in this executable.

#include <smd/cps/instructions.hpp>
#include <smd/cps/linear_program.hpp>

#include <beman/execution/execution.hpp>

#include <tuple>

struct quadratic {
    static constexpr auto operator()() -> char const * {
        return "(+ (! (* x x)) (! (- 10 3)))";
    }
};

using program = smd::cps::linear_program<quadratic>;

int main(int argc, char **) {
    namespace ex = beman::execution;
    auto const result = ex::sync_wait(
        ex::write_env(program{}, smd::cps::x_environment{argc + 4}));
    return result.has_value() && std::get<0>(*result) == 32 ? 0 : 1;
}
