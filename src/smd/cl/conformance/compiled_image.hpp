// src/smd/cl/conformance/compiled_image.hpp                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_CONFORMANCE_COMPILED_IMAGE_HPP
#define SRC_SMD_CL_CONFORMANCE_COMPILED_IMAGE_HPP

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/conformance/image.hpp>
#include <smd/cl/eval/machine.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <span>
#include <string_view>

/// Calls into an image whose storage grows, compiled once.
///
/// An image the compiler built has the driver's default capacities, and a
/// call into it has what the program left of them. @ref
/// smd::cl::conformance::grow gives the image storage that grows, and
/// @ref smd::cl::conformance::run_function calls into that: a program
/// read, expanded and elaborated by the compiler, run in the executable
/// with the memory the executable has.
///
/// The machine for a growing image is a second instantiation of the
/// machine, so it is compiled in a unit of its own, `compiled_image.cpp`,
/// beside the one `compiled_driver.cpp` compiles.

namespace smd::cl::conformance {

/// The report at the driver's default capacities with storage that grows.
using growing_report = basic_program_report<eval::growing(default_limits)>;

/// Returns @p image with storage that grows, as
/// @ref with_growing_storage does, in code compiled once.
[[nodiscard]] auto grow(program_report const &image) -> growing_report;

/// Calls the function named @p name in @p image on @p args as
/// @ref call_function does, in code compiled once.
[[nodiscard]] auto run_function(growing_report const &image,
                                std::string_view name,
                                std::span<eval::value const> args)
    -> growing_report;

/// Calls the function named @p name in @p image on @p args, in the image
/// itself, as @ref call_function_in_place does, in code compiled once.
///
/// This is the call for a program that runs for a while: it does not copy
/// the heap, so it costs what the call does however much the image holds.
[[nodiscard]] auto run_function_in_place(growing_report &image,
                                         std::string_view name,
                                         std::span<eval::value const> args)
    -> eval::outcome;

} // namespace smd::cl::conformance

#endif
