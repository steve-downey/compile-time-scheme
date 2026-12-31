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
#include <functional>
#include <numeric>
#include <optional>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

/// The toy source language: fully parenthesised prefix arithmetic over
/// integers, with one free variable `x` and one serious operator, `!`.
///
/// `(! e)` has the value of `e`. It stands for a term that may call a
/// function or suspend, so an encoding that separates serious terms from
/// trivial ones has to complete it through a continuation.
///
/// This is scaffolding for the generators in <smd/cps/compile_program.hpp>
/// and <smd/cps/linear_plan.hpp>, and is meant to be replaced by the real
/// reader and elaborator. It is an ordinary `constexpr` parser; nothing in it
/// knows about reflection.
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

/// The serious operator, `!`, of one operand.
struct perform_form {
    // HIDDEN FRIEND
    friend constexpr auto operator==(perform_form, perform_form)
        -> bool = default;
};

/// What a branch of an expression can be.
using form = std::variant<operation, perform_form>;

/// How many operands @p head takes.
[[nodiscard]] constexpr auto operand_count(form const &head) -> int;

/// A parsed expression of at most @p Capacity nodes.
template <int Capacity>
using expression = cl::foundation::tagged_tree<term, form, Capacity, 2>;

/// Counts the nodes of the expression in @p source, without parsing it:
/// every node is written with exactly one atom, its operator or itself. For
/// malformed source the count is still enough to parse it with.
[[nodiscard]] constexpr auto count_nodes(std::string_view source) -> int;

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
    form head{};                                      ///< Its operator.
    cl::foundation::static_vector<int, 2> operands{}; ///< Finished operands.
};

/// The parser as a small-step machine. A step consumes one token, or an
/// opening parenthesis with the operator that must follow it.
///
/// The nesting is held in @c open_ and not in the C++ call stack, so source
/// depth is not limited by `-fconstexpr-depth`.
template <int Capacity>
class parse_machine {
  public:
    /// Starts a parse at the beginning of @p source.
    constexpr explicit parse_machine(std::string_view source);

    /// Consumes the next token, or finishes.
    constexpr auto step() -> cl::foundation::step_status;

    /// The outcome.
    /// @pre step() has returned @c done.
    [[nodiscard]] constexpr auto outcome() const
        -> cl::foundation::result<expression<Capacity>>;

  private:
    constexpr auto fail(char const *message) -> cl::foundation::step_status;
    constexpr auto fail_operand_count(form const &head)
        -> cl::foundation::step_status;
    constexpr auto finish() -> cl::foundation::step_status;
    constexpr auto open() -> cl::foundation::step_status;
    constexpr auto close() -> cl::foundation::step_status;
    constexpr auto atom(std::string_view text) -> cl::foundation::step_status;
    constexpr auto deliver(int node) -> cl::foundation::step_status;

    /// Moves @c at_ to the next token, or to the end of the source.
    constexpr auto find_token() -> void;

    /// Consumes and returns the atom at @c at_; empty if there is none.
    constexpr auto take_atom() -> std::string_view;

    std::string_view source_;
    std::size_t at_ = 0;   // start of the current token
    std::size_t next_ = 0; // first character not yet consumed
    std::vector<open_form> open_{};
    expression<Capacity> tree_{};
    std::optional<cl::foundation::parse_error> failure_{};
};

/// Whether @p character ends an atom.
[[nodiscard]] constexpr auto is_delimiter(char character) -> bool;

/// Reads an operator name.
[[nodiscard]] constexpr auto as_form(std::string_view text)
    -> std::optional<form>;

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

constexpr auto smd::cps::operand_count(form const &head) -> int {
    return std::holds_alternative<perform_form>(head) ? 1 : 2;
}

constexpr auto smd::cps::count_nodes(std::string_view source) -> int {
    auto const starts_atom = [](char before, char here) {
        return detail::is_delimiter(before) && !detail::is_delimiter(here) ? 1
                                                                           : 0;
    };
    if (source.empty()) {
        return 0;
    }
    return std::transform_reduce(
        source.begin(), source.end() - 1, source.begin() + 1,
        starts_atom(' ', source.front()), std::plus{}, starts_atom);
}

constexpr auto smd::cps::detail::is_delimiter(char character) -> bool {
    return character == ' ' || character == '\t' || character == '\n' ||
           character == '(' || character == ')';
}

constexpr auto smd::cps::detail::as_form(std::string_view text)
    -> std::optional<form> {
    if (text == "+") {
        return operation::add;
    }
    if (text == "-") {
        return operation::subtract;
    }
    if (text == "*") {
        return operation::multiply;
    }
    if (text == "!") {
        return perform_form{};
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
    : source_{source} {
    open_.reserve(source.size());
}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::step()
    -> cl::foundation::step_status {
    find_token();
    if (at_ == source_.size()) {
        return finish();
    }
    if (tree_.root() >= 0) {
        return fail("unexpected text after the expression");
    }
    if (source_[at_] == '(') {
        next_ = at_ + 1;
        return open();
    }
    if (source_[at_] == ')') {
        next_ = at_ + 1;
        return close();
    }
    return atom(take_atom());
}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::find_token() -> void {
    at_ = std::min(source_.find_first_not_of(" \t\n", next_), source_.size());
}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::take_atom()
    -> std::string_view {
    next_ = std::min(source_.find_first_of(" \t\n()", at_), source_.size());
    return source_.substr(at_, next_ - at_);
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
constexpr auto
smd::cps::detail::parse_machine<Capacity>::fail_operand_count(form const &head)
    -> cl::foundation::step_status {
    return fail(operand_count(head) == 1 ? "! takes one operand"
                                         : "an operator takes two operands");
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
constexpr auto smd::cps::detail::parse_machine<Capacity>::open()
    -> cl::foundation::step_status {
    find_token();
    if (at_ == source_.size()) {
        return fail("missing closing parenthesis");
    }
    std::optional<form> const head = as_form(take_atom());
    if (!head.has_value()) {
        return fail("expected an operator: +, -, * or !");
    }
    open_.push_back({*head, {}});
    return cl::foundation::step_status::running;
}

template <int Capacity>
constexpr auto smd::cps::detail::parse_machine<Capacity>::close()
    -> cl::foundation::step_status {
    if (open_.empty()) {
        return fail("unmatched closing parenthesis");
    }
    open_form const closed = open_.back();
    if (closed.operands.size() != operand_count(closed.head)) {
        return fail_operand_count(closed.head);
    }
    if (tree_.size() == Capacity) {
        return fail("expression has too many nodes");
    }
    open_.pop_back();
    return deliver(tree_.add_branch(closed.head, closed.operands));
}

template <int Capacity>
constexpr auto
smd::cps::detail::parse_machine<Capacity>::atom(std::string_view text)
    -> cl::foundation::step_status {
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
    open_form &inner = open_.back();
    if (inner.operands.size() == operand_count(inner.head)) {
        return fail_operand_count(inner.head);
    }
    inner.operands.push_back(node);
    return cl::foundation::step_status::running;
}

template <int Capacity>
constexpr auto smd::cps::parse_expression(std::string_view source)
    -> cl::foundation::result<expression<Capacity>> {
    detail::parse_machine<Capacity> machine{source};
    // A loop and not foundation::trampoline, whose std::invoke is about a
    // third of what parsing costs against `-fconstexpr-ops-limit`. It ends,
    // because every step but the last consumes at least one character.
    while (machine.step() == cl::foundation::step_status::running) {
    }
    return machine.outcome();
}

#endif
