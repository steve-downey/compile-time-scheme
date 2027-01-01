// src/smd/cps/expression.hpp                                         -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_EXPRESSION_HPP
#define SRC_SMD_CPS_EXPRESSION_HPP

#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/source_pos.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cps/operation.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <optional>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

/// The toy source language: fully parenthesised prefix arithmetic over
/// integers, with one free variable `x`.
///
/// This is scaffolding for the generator in <smd/cps/compile_program.hpp>
/// and is meant to be replaced by the real reader and elaborator. It is an
/// ordinary `constexpr` parser; nothing in it knows about reflection.
namespace smd::cps {

/// An integer literal in source.
struct literal_term {
    int value{}; ///< The integer written.
    // HIDDEN FRIEND
    friend constexpr auto operator==(literal_term, literal_term)
        -> bool = default;
};

/// An occurrence of the free variable `x`.
struct variable_term {
    // HIDDEN FRIEND
    friend constexpr auto operator==(variable_term, variable_term)
        -> bool = default;
};

/// What a leaf of an expression can be.
using term = std::variant<literal_term, variable_term>;

/// A parsed expression of at most @p Capacity nodes.
template <int Capacity>
using expression = cl::foundation::tagged_tree<term, operation, Capacity, 2>;

/// Parses @p source as one expression.
///
/// @tparam Capacity The most nodes the expression may have.
/// @return The tree, or the first error with its position.
template <int Capacity>
[[nodiscard]] constexpr auto parse_expression(std::string_view source)
    -> cl::foundation::result<expression<Capacity>>;

namespace detail {

/// A parenthesised form whose closing parenthesis has not been read.
struct open_form {
    std::optional<operation> op{};                    ///< Set once read.
    cl::foundation::static_vector<int, 2> operands{}; ///< Finished operands.
};

/// The parser as a small-step machine that consumes one token a step.
///
/// The nesting is held in @c open_ and not in the C++ call stack, so source
/// depth is not limited by `-fconstexpr-depth`.
template <int Capacity>
class parse_machine {
  public:
    /// Starts a parse at the beginning of @p source.
    constexpr explicit parse_machine(std::string_view source);

    /// Consumes one token, or finishes.
    constexpr auto step() -> cl::foundation::step_status;

    /// The outcome.
    /// @pre step() has returned @c done.
    [[nodiscard]] constexpr auto outcome() const
        -> cl::foundation::result<expression<Capacity>>;

  private:
    constexpr auto fail(char const *message) -> cl::foundation::step_status;
    constexpr auto finish() -> cl::foundation::step_status;
    constexpr auto close() -> cl::foundation::step_status;
    constexpr auto atom(std::string_view text) -> cl::foundation::step_status;
    constexpr auto deliver(int node) -> cl::foundation::step_status;

    std::string_view source_;
    std::size_t at_ = 0;   // start of the current token
    std::size_t next_ = 0; // first character not yet consumed
    std::vector<open_form> open_{};
    expression<Capacity> tree_{};
    std::optional<cl::foundation::parse_error> failure_{};
};

/// Reads an operator name.
[[nodiscard]] constexpr auto as_operation(std::string_view text)
    -> std::optional<operation>;

/// Reads a whole token as a decimal @c int; empty if it is not one or does
/// not fit.
[[nodiscard]] constexpr auto as_integer(std::string_view text)
    -> std::optional<int>;

/// The line and column of @p offset within @p source.
[[nodiscard]] constexpr auto position_of(std::string_view source,
                                         std::size_t offset)
    -> cl::foundation::source_pos;

} // namespace detail

} // namespace smd::cps

constexpr auto smd::cps::detail::as_operation(std::string_view text)
    -> std::optional<operation> {
    if (text == "+") {
        return operation::add;
    }
    if (text == "-") {
        return operation::subtract;
    }
    if (text == "*") {
        return operation::multiply;
    }
    return std::nullopt;
}

constexpr auto smd::cps::detail::as_integer(std::string_view text)
    -> std::optional<int> {
    int value = 0;
    char const *const last = text.data() + text.size();
    auto const [end, code] = std::from_chars(text.data(), last, value);
    if (code != std::errc{} || end != last) {
        return std::nullopt;
    }
    return value;
}

constexpr auto smd::cps::detail::position_of(std::string_view source,
                                             std::size_t offset)
    -> cl::foundation::source_pos {
    std::string_view const before = source.substr(0, offset);
    std::size_t const last_newline = before.rfind('\n');
    std::size_t const line_start =
        last_newline == std::string_view::npos ? 0 : last_newline + 1;
    return {static_cast<int>(offset),
            1 + static_cast<int>(std::ranges::count(before, '\n')),
            1 + static_cast<int>(offset - line_start)};
}

template <int Capacity>
constexpr smd::cps::detail::parse_machine<Capacity>::parse_machine(
    std::string_view source)
    : source_{source} {}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::step()
    -> cl::foundation::step_status {
    constexpr std::string_view blank = " \t\n";
    constexpr std::string_view delimiter = " \t\n()";

    at_ = std::min(source_.find_first_not_of(blank, next_), source_.size());
    if (at_ == source_.size()) {
        return finish();
    }
    if (tree_.root() >= 0) {
        return fail("unexpected text after the expression");
    }
    if (source_[at_] == '(') {
        next_ = at_ + 1;
        open_.push_back({});
        return cl::foundation::step_status::running;
    }
    if (source_[at_] == ')') {
        next_ = at_ + 1;
        return close();
    }
    next_ = std::min(source_.find_first_of(delimiter, at_), source_.size());
    return atom(source_.substr(at_, next_ - at_));
}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::outcome() const
    -> cl::foundation::result<expression<Capacity>> {
    if (failure_.has_value()) {
        return *failure_;
    }
    return tree_;
}

template <int Capacity>
constexpr auto
smd::cps::detail::parse_machine<Capacity>::fail(char const *message)
    -> cl::foundation::step_status {
    failure_ = cl::foundation::parse_error{position_of(source_, at_), message};
    return cl::foundation::step_status::done;
}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::finish()
    -> cl::foundation::step_status {
    if (!open_.empty()) {
        return fail("missing closing parenthesis");
    }
    if (tree_.root() < 0) {
        return fail("expected an expression");
    }
    return cl::foundation::step_status::done;
}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::close()
    -> cl::foundation::step_status {
    if (open_.empty()) {
        return fail("unmatched closing parenthesis");
    }
    open_form const form = open_.back();
    if (!form.op.has_value()) {
        return fail("expected an operator: +, - or *");
    }
    if (form.operands.size() != 2) {
        return fail("an operator takes two operands");
    }
    if (tree_.size() == Capacity) {
        return fail("expression has too many nodes");
    }
    open_.pop_back();
    return deliver(tree_.add_branch(*form.op, form.operands));
}

template <int Capacity>
constexpr auto
smd::cps::detail::parse_machine<Capacity>::atom(std::string_view text)
    -> cl::foundation::step_status {
    if (!open_.empty() && !open_.back().op.has_value()) {
        open_.back().op = as_operation(text);
        return open_.back().op.has_value()
                   ? cl::foundation::step_status::running
                   : fail("expected an operator: +, - or *");
    }
    if (tree_.size() == Capacity) {
        return fail("expression has too many nodes");
    }
    if (text == "x") {
        return deliver(tree_.add_leaf(variable_term{}));
    }
    if (std::optional<int> const value = as_integer(text)) {
        return deliver(tree_.add_leaf(literal_term{*value}));
    }
    return fail("expected x or an integer that fits in int");
}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::deliver(int node)
    -> cl::foundation::step_status {
    if (open_.empty()) {
        tree_.set_root(node);
        return cl::foundation::step_status::running;
    }
    if (open_.back().operands.size() == 2) {
        return fail("an operator takes two operands");
    }
    open_.back().operands.push_back(node);
    return cl::foundation::step_status::running;
}

template <int Capacity>
constexpr auto smd::cps::parse_expression(std::string_view source)
    -> cl::foundation::result<expression<Capacity>> {
    // Every step but the last consumes at least one character.
    int const budget = static_cast<int>(source.size()) + 1;
    detail::parse_machine<Capacity> machine{source};
    auto const taken = cl::foundation::trampoline(
        machine, budget, [](auto &state) { return state.step(); });
    if (!taken.has_value()) {
        return taken.error();
    }
    return machine.outcome();
}

#endif
