// src/smd/cps/malformed_linear.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Must not compile, like malformed_source.cpp, for the linear encoding.

#include <smd/cps/linear_program.hpp>
#include <smd/cps/run_program.hpp>

struct malformed {
    static constexpr auto operator()() -> char const * {
        return "(+ 1\n   (? x 2))";
    }
};

static_assert(smd::cps::run_program(smd::cps::linear_program<malformed>{}));

int main() {}
