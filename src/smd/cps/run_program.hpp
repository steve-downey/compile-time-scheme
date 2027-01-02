// src/smd/cps/run_program.hpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_RUN_PROGRAM_HPP
#define SRC_SMD_CPS_RUN_PROGRAM_HPP

#include <beman/execution/execution.hpp>

#include <optional>
#include <utility>

namespace smd::cps {

/// A receiver that records the value it is completed with.
///
/// @tparam Env The environment it offers to the program.
template <class Env>
struct recording_receiver {
    using receiver_concept = beman::execution::receiver_tag;

    std::optional<int> *result;    ///< Where the value goes.
    [[no_unique_address]] Env env; ///< What the program can query.

    constexpr auto set_value(int value) && noexcept -> void;
    [[nodiscard]] constexpr auto get_env() const noexcept -> Env;
};

/// Connects @p program to a recording receiver whose environment is @p env,
/// starts it, and returns what it completed with.
///
/// Usable in a constant expression, unlike `sync_wait`. The program must
/// complete before `start` returns; the result is empty if it did not.
template <class Program, class Env = beman::execution::env<>>
[[nodiscard]] constexpr auto run_program(Program program, Env env = {})
    -> std::optional<int>;

} // namespace smd::cps

template <class Env>
constexpr auto
smd::cps::recording_receiver<Env>::set_value(int value) && noexcept -> void {
    *result = value;
}

template <class Env>
constexpr auto smd::cps::recording_receiver<Env>::get_env() const noexcept
    -> Env {
    return env;
}

template <class Program, class Env>
constexpr auto smd::cps::run_program(Program program, Env env)
    -> std::optional<int> {
    std::optional<int> result;
    auto operation = std::move(program).connect(
        recording_receiver<Env>{&result, std::move(env)});
    operation.start();
    return result;
}

#endif
