// src/smd/cps/malformed_core.cpp                                      -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Must not compile. The diagnostic must give the position in the Common Lisp
// source below.

#include <smd/cps/core_program.hpp>

struct malformed {
    static constexpr auto operator()() -> char const * {
        return "(+ 1\n   (car";
    }
};

smd::cps::core_program<malformed> program;

int main() {}
