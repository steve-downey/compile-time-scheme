// src/smd/cps/compile_program.hpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_COMPILE_PROGRAM_HPP
#define SRC_SMD_CPS_COMPILE_PROGRAM_HPP

#include <smd/cl/foundation/node_f.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cps/expression.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/operation.hpp>

#include <array>
#include <charconv>
#include <exception>
#include <limits>
#include <meta>
#include <string>
#include <string_view>
#include <variant>

namespace smd::cps {

/// Why a source string could not be compiled.
///
/// Thrown during constant evaluation. Uncaught, it makes the compiler print
/// @ref what as part of its diagnostic.
class compile_error : public std::exception {
  public:
    /// Describes @p error.
    constexpr explicit compile_error(cl::foundation::parse_error const &error);

    /// The position and the problem, as one line of text.
    [[nodiscard]] constexpr auto what() const noexcept -> char const * override;

  private:
    std::string message_;
};

/// Compiles @p source to the reflection of a sender type.
///
/// Splicing the result gives the program:
/// @code
/// using program = [:compile_program("(+ (* x x) 1)"):];
/// @endcode
///
/// @tparam Capacity The most nodes the expression may have.
/// @throws compile_error if @p source is malformed.
template <int Capacity = 128>
[[nodiscard]] consteval auto compile_program(std::string_view source)
    -> std::meta::info;

namespace detail {

/// @p value in decimal. `std::to_string` is not `constexpr` in GCC 16.
[[nodiscard]] constexpr auto to_decimal(int value) -> std::string;

/// The sender type for a leaf.
[[nodiscard]] consteval auto generate(literal_term leaf) -> std::meta::info;
[[nodiscard]] consteval auto generate(variable_term leaf) -> std::meta::info;

/// The generator's algebra: one layer of tree whose children are already
/// sender types, to the sender type for the layer. The carrier is
/// `std::meta::info`, and the recursion is the scheme's.
[[nodiscard]] consteval auto
generate(cl::foundation::node_f<term, form, std::meta::info, 2> const &layer)
    -> std::meta::info;

} // namespace detail

} // namespace smd::cps

constexpr auto smd::cps::detail::to_decimal(int value) -> std::string {
    std::array<char, std::numeric_limits<int>::digits10 + 2> buffer{};
    auto const written =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return {buffer.data(), written.ptr};
}

constexpr smd::cps::compile_error::compile_error(
    cl::foundation::parse_error const &error)
    : message_{"line " + detail::to_decimal(error.where.line) + ", column " +
               detail::to_decimal(error.where.column) + ": " + error.message} {}

constexpr auto smd::cps::compile_error::what() const noexcept -> char const * {
    return message_.c_str();
}

consteval auto smd::cps::detail::generate(literal_term leaf)
    -> std::meta::info {
    return std::meta::substitute(^^literal,
                                 {
                                     std::meta::reflect_constant(leaf.value)});
}

consteval auto smd::cps::detail::generate(variable_term) -> std::meta::info {
    return ^^variable;
}

consteval auto smd::cps::detail::generate(
    cl::foundation::node_f<term, form, std::meta::info, 2> const &layer)
    -> std::meta::info {
    if (auto const *leaf = std::get_if<term>(&layer)) {
        return std::visit(
            [](auto alternative) consteval { return generate(alternative); },
            *leaf);
    }
    auto const &branch = std::get<1>(layer);
    auto const *op = std::get_if<operation>(&branch.tag);
    if (op == nullptr) {
        // `!`: every node of this encoding already completes through a
        // continuation, so there is nothing to add to the operand.
        return branch.children[0];
    }
    return std::meta::substitute(^^binary,
                                 {
                                     std::meta::reflect_constant(*op),
                                     branch.children[0], branch.children[1]});
}

template <int Capacity>
consteval auto smd::cps::compile_program(std::string_view source)
    -> std::meta::info {
    auto const parsed = parse_expression<Capacity>(source);
    if (!parsed.has_value()) {
        throw compile_error{parsed.error()};
    }
    return cl::foundation::cata<std::meta::info>(
        parsed.value(),
        [](cl::foundation::node_f<term, form, std::meta::info, 2> const
               &layer) consteval { return detail::generate(layer); });
}

#endif
