// src/smd/cps/chain.hpp                                              -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CHAIN_HPP
#define SRC_SMD_CPS_CHAIN_HPP

namespace smd::cps {

/// How one instruction hands over to the next.
enum class chain : unsigned char {
    call,      ///< It calls the next. The stack is as deep as the program.
    tail_call, ///< It calls the next with `[[gnu::musttail]]`.
    loop       ///< It returns the next one's index to a loop.
};

} // namespace smd::cps

#endif
