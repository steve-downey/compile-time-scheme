// src/smd/cl/conformance/compiled_driver.hpp                      -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_CONFORMANCE_COMPILED_DRIVER_HPP
#define SRC_SMD_CL_CONFORMANCE_COMPILED_DRIVER_HPP

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/conformance/image.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <span>
#include <string_view>

/// The driver at its default capacities, compiled once.
///
/// @ref smd::cl::conformance::evaluate_program is a template over its
/// capacities and is defined in a header. A translation unit that calls it
/// at run time therefore compiles the reader, the expander, the elaborator
/// and the machine for itself, and at `-O3` under the sanitizers that is
/// most of what such a unit costs to build. The functions here let a unit
/// that wants the default capacities call one copy, compiled in
/// `compiled_driver.cpp`.
///
/// Nothing here changes a constant evaluation, which the compiler performs
/// in every unit that asks for one.

namespace smd::cl::conformance {

/// Runs @p source as @ref evaluate_program does at its default capacities,
/// in code compiled once.
/// @param source       One or more top-level forms.
/// @param witness_name A symbol name to check for a function definition
///                     after the run, or empty to skip the check.
[[nodiscard]] auto run_program(std::string_view source,
                               std::string_view witness_name = {})
    -> program_report;

/// Calls the function named @p name in @p image on @p args as
/// @ref call_function does, in code compiled once.
///
/// The image may have been built anywhere, and in particular by the
/// compiler, as a `constexpr` variable: then the program was read, expanded
/// and elaborated in a constant evaluation, and only the machine runs here.
[[nodiscard]] auto run_function(program_report const &image,
                                std::string_view name,
                                std::span<eval::value const> args)
    -> program_report;

/// Calls the function named @p name in @p image on @p args, in the image
/// itself, as @ref call_function_in_place does, in code compiled once.
[[nodiscard]] auto run_function_in_place(program_report &image,
                                         std::string_view name,
                                         std::span<eval::value const> args)
    -> eval::outcome;

/// @ref evaluate_program at its default capacities in a constant
/// evaluation, and @ref run_program at run time.
///
/// For a predicate that is checked twice, by `static_assert` and again by a
/// run-time test: the constant evaluation is the compiler's, and the
/// run-time check calls the compiled copy.
[[nodiscard]] constexpr auto
evaluate_or_run_program(std::string_view source,
                        std::string_view witness_name = {}) -> program_report;

constexpr auto evaluate_or_run_program(std::string_view source,
                                       std::string_view witness_name)
    -> program_report {
    if consteval {
        return evaluate_program(source, witness_name);
    } else {
        return run_program(source, witness_name);
    }
}

} // namespace smd::cl::conformance

#endif
