// src/smd/cl/conformance/compiled_driver.cpp                      -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/compiled_driver.hpp>

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/conformance/image.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <span>
#include <string_view>

namespace smd::cl::conformance {

auto run_program(std::string_view source, std::string_view witness_name)
    -> program_report {
    return evaluate_program(source, witness_name);
}

auto run_function(program_report const &image, std::string_view name,
                  std::span<eval::value const> args) -> program_report {
    return call_function(image, name, args);
}

auto run_function_in_place(program_report &image, std::string_view name,
                           std::span<eval::value const> args) -> eval::outcome {
    return call_function_in_place(image, name, args);
}

} // namespace smd::cl::conformance
