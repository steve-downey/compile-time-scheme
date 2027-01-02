// src/smd/cps/unsupported_core.cpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Must not compile. The diagnostic must name the form.

#include <smd/cps/core_program.hpp>

struct unsupported {
    static constexpr auto operator()() -> char const * {
        return "(block a (return-from a 1))";
    }
};

smd::cps::core_program<unsupported> program;

int main() {}
