// src/smd/cps/task_in_constant.cpp                                   -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// This file must not compile. A test builds it and checks that the reason is
// that a coroutine cannot be constexpr, which is why a program built from
// `task` has no compile-time twin.

#include <beman/execution/task.hpp>

constexpr auto one() -> beman::execution::task<int> { co_return 1; }

int main() {}
