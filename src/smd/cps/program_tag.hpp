// src/smd/cps/program_tag.hpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_PROGRAM_TAG_HPP
#define SRC_SMD_CPS_PROGRAM_TAG_HPP

#include <concepts>
#include <string_view>
#include <type_traits>

namespace smd::cps {

/// A type that stands for a program and is named instead of it.
///
/// Calling it gives the source text, as anything a `std::string_view` can
/// be made from. The type's own name appears in every symbol of the compiled
/// program, so it should be short: a declared struct, or a closure type.
template <class Tag>
concept program_tag = std::is_empty_v<Tag> && std::default_initializable<Tag> &&
                      requires(Tag tag) {
                          { tag() } -> std::convertible_to<std::string_view>;
                      };

} // namespace smd::cps

#endif
