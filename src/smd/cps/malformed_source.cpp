// src/smd/cps/malformed_source.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Must not compile. A test builds this file and checks what the compiler
// says about it.

#include <smd/cps/compile_program.hpp>

using program = [:smd::cps::compile_program("(+ 1\n   (? x 2))"):];

int main() {}
