// src/smd/cps/task_baseline.test.cpp                                 -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The recursive function of recursive_functions.hpp written with `task`, as
// what <smd/cps/erased_sender.hpp> is measured against. It has no compile-time
// twin; task_in_constant.cpp records what the compiler says of one.

#include <beman/execution/execution.hpp>
#include <beman/execution/task.hpp>
#include <catch2/catch_test_macros.hpp>

#include <tuple>

namespace ex = beman::execution;

namespace {

/// The least that `task` can be asked for: it stays where it is, so nothing
/// about its scheduler is erased.
struct inline_context {
    using scheduler_type = ex::inline_scheduler;
};

struct default_context {};

template <class Context>
auto triangle_task(int n) -> ex::task<int, Context> {
    if (n == 0) {
        co_return 0;
    }
    co_return n + co_await triangle_task<Context>(n - 1);
}

} // namespace

TEST_CASE("TaskBaselineTest - RecursionAgrees") {
    auto const general = ex::sync_wait(triangle_task<default_context>(40));
    REQUIRE(general.has_value());
    CHECK(std::get<0>(*general) == 820);

    auto const least = ex::sync_wait(triangle_task<inline_context>(40));
    REQUIRE(least.has_value());
    CHECK(std::get<0>(*least) == 820);
}
