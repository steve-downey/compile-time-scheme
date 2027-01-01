// src/smd/cl/conformance/compiled_image.cpp                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/compiled_image.hpp>

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/conformance/image.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <span>
#include <string_view>

namespace smd::cl::conformance {

auto grow(program_report const &image) -> growing_report {
    return with_growing_storage(image);
}

auto run_function(growing_report const &image, std::string_view name,
                  std::span<eval::value const> args) -> growing_report {
    return call_function(image, name, args);
}

auto run_function_in_place(growing_report &image, std::string_view name,
                           std::span<eval::value const> args) -> eval::outcome {
    return call_function_in_place(image, name, args);
}

} // namespace smd::cl::conformance
