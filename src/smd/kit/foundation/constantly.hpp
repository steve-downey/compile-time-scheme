// src/smd/kit/foundation/constantly.hpp                             -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_KIT_FOUNDATION_CONSTANTLY_HPP
#define SRC_SMD_KIT_FOUNDATION_CONSTANTLY_HPP

namespace smd::kit::foundation {

/// A function that ignores its argument and returns a copy of the value it
/// holds.
///
/// The derived typeclass operations use it where a capturing lambda would
/// otherwise stand in a @c requires-clause. A lambda written in a
/// declaration has a closure type of its own in every translation unit, so
/// two units declare different functions under one name, and a module
/// interface that reaches the declaration is rejected for exposing an
/// entity local to its translation unit. A named type is the same type
/// everywhere.
///
/// @tparam T The type of the held value, which every call returns by copy.
template <class T>
struct constantly {
    T value; ///< The value every call returns.

    /// Returns a copy of the held value, whatever the argument is.
    template <class A>
    constexpr auto operator()(A const &) const -> T;
};

template <class T>
template <class A>
constexpr auto constantly<T>::operator()(A const &) const -> T {
    return value;
}

} // namespace smd::kit::foundation

#endif
