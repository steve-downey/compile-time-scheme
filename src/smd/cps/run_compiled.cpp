// src/smd/cps/run_compiled.cpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// A program that only uses a compiled program. The build inspects this
// executable's symbols to show that nothing of the source tree or its parser
// is left in it, so it must not call either.

#include <smd/cps/compile_program.hpp>
#include <smd/cps/instructions.hpp>

#include <beman/execution/execution.hpp>

#include <tuple>

using program = [:smd::cps::compile_program("(+ (* x x) (- 10 3))"):];

int main(int argc, char **) {
    namespace ex = beman::execution;
    auto const result = ex::sync_wait(
        ex::write_env(program{}, smd::cps::x_environment{argc + 4}));
    return result.has_value() && std::get<0>(*result) == 32 ? 0 : 1;
}
