// src/smd/cl/eval/builtin_image.hpp                              -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_BUILTIN_IMAGE_HPP
#define SRC_SMD_CL_EVAL_BUILTIN_IMAGE_HPP

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/result.hpp>

namespace smd::cl::eval {

/// A symbol table as @ref install_builtins leaves it, kept with what that
/// call returned.
///
/// What installing does to a new table depends on nothing but the table's
/// type, so it is the same for every program. A program that starts from a
/// copy of this pays for the copy and not for the installing.
///
/// @tparam SymbolTable The table type, capacities included.
template <class SymbolTable>
struct builtin_image {
    SymbolTable symbols{}; ///< The table after installing.
    /// `NIL` and `T`, or why installing failed. A table too small for the
    /// builtins is kept as it stood when it ran out of room.
    foundation::result<standard_symbols> known;
};

/// Installs the builtins in a new table and returns the table with the
/// result of installing.
template <class SymbolTable>
[[nodiscard]] constexpr auto make_builtin_image() -> builtin_image<SymbolTable>;

/// The image for @p SymbolTable, made once for each table type that a
/// translation unit uses.
template <class SymbolTable>
inline constexpr builtin_image<SymbolTable> installed_builtins =
    make_builtin_image<SymbolTable>();

template <class SymbolTable>
constexpr auto make_builtin_image() -> builtin_image<SymbolTable> {
    SymbolTable symbols{};
    auto const known = install_builtins(symbols);
    return builtin_image<SymbolTable>{symbols, known};
}

} // namespace smd::cl::eval

#endif
