// src/smd/cl/conformance/compiled_driver.cpp                      -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/compiled_driver.hpp>

#include <smd/cl/conformance/driver.hpp>

#include <string_view>

namespace smd::cl::conformance {

auto run_program(std::string_view source, std::string_view witness_name)
    -> program_report {
    return evaluate_program(source, witness_name);
}

} // namespace smd::cl::conformance
