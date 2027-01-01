// src/smd/cps/operation.hpp                                          -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_OPERATION_HPP
#define SRC_SMD_CPS_OPERATION_HPP

#include <utility>

namespace smd::cps {

/// The arithmetic operations of the toy language.
///
/// The one vocabulary the source tree and the compiled program share, so it
/// has a header of its own: a program type names an @ref operation, and must
/// not drag the tree in to do it.
enum class operation : unsigned char { add, subtract, multiply };

/// Applies @p op to @p lhs and @p rhs, in that order.
/// @pre The mathematical result is representable as an @c int. Violating it
///      is a diagnosed error in a constant expression and undefined at
///      runtime.
[[nodiscard]] constexpr auto apply_operation(operation op, int lhs, int rhs)
    -> int;

} // namespace smd::cps

constexpr auto smd::cps::apply_operation(operation op, int lhs, int rhs)
    -> int {
    switch (op) {
    case operation::add:
        return lhs + rhs;
    case operation::subtract:
        return lhs - rhs;
    case operation::multiply:
        return lhs * rhs;
    }
    std::unreachable();
}

#endif
