// src/smd/cps/cps_form.hpp                                           -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CPS_FORM_HPP
#define SRC_SMD_CPS_CPS_FORM_HPP

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cps/compile_program.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <functional>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// A program in continuation-passing form.
///
/// The form describes a machine and not a C++ encoding: it has names and
/// labels, and no places in a frame, instructions or senders.
///
/// - A *name* stands for a value and is defined once.
/// - A *continuation* is a labelled block with parameters. Its body binds
///   names to trivial terms and then does one of three things: it calls a
///   continuation, it calls one of two continuations according to a test, or
///   it performs a serious term and gives the result to a continuation.
/// - A *trivial term* is an expression over names. Control never comes back
///   into the middle of one, but it can leave: a trivial term that signals
///   ends the program.
///
/// Names and labels are scoped. A continuation is defined in the scope of
/// another, sees the names that one defines, and can be called from anywhere
/// inside that scope. So a use of a name is always dominated by its
/// definition, and the parameter of a continuation that is called from two
/// places is what static single assignment writes as a phi.
namespace smd::cps {

/// What a trivial term is.
enum class cps_expression_kind : unsigned char {
    // Constants that need no heap.
    fixnum,       ///< The fixnum @c first.
    character,    ///< The character @c first.
    symbol,       ///< The symbol whose id is @c first.
    single_float, ///< The bits @c first.
    double_float, ///< The bits @c first (low) and @c second (high).
    // Constants that are made in the heap each time they are evaluated.
    string, ///< The @c second characters from @c first in the form's text.
    bignum, ///< The @c second digits from @c first in the form's digits.
    ratio,  ///< Two operands, both integer constants, in lowest terms.
    // Everything else.
    name,   ///< The value of the name @c first.
    apply,  ///< The builtin @c op, applied to the operands.
    choose, ///< Three operands: a test, and what to evaluate if it is true or
            ///< `nil`. Only one of the two is evaluated.
    bind,   ///< Two operands: a value for the name @c first, and a term in
            ///< which that name can be used.
    signal  ///< No value: ends the program with the message that is the
            ///< @c second characters from @c first in the form's text.
};

/// One node of a trivial term.
///
/// A term is stored in the order it is evaluated, operands before the node
/// that uses them, so a node and everything under it are the @c size nodes
/// that end with it.
struct cps_expression {
    cps_expression_kind kind{}; ///< What it is.
    cl::eval::builtin_op op{};  ///< For @c apply.
    bool negative{};            ///< For @c bignum.
    int size{1};                ///< Nodes of this term, itself included.
    int count{};                ///< How many operands.
    int first{};                ///< See @ref cps_expression_kind.
    int second{};               ///< See @ref cps_expression_kind.

    // HIDDEN FRIEND
    friend constexpr auto operator==(cps_expression const &,
                                     cps_expression const &) -> bool = default;
};

/// The definition of a name by a trivial term.
struct cps_binding {
    int name{};       ///< What is defined.
    int expression{}; ///< The last node of the term.

    // HIDDEN FRIEND
    friend constexpr auto operator==(cps_binding, cps_binding)
        -> bool = default;
};

/// How a continuation may be entered.
enum class cps_entry : unsigned char {
    /// By a jump. Every call of it is in the function body that defines it,
    /// and it does not outlive that body's frame.
    direct,
    /// Only through a receiver that does not say what it is. A function
    /// returns to it, or a closure, a nonlocal exit or a host sender holds
    /// it.
    erased
};

/// What a continuation does last.
enum class cps_end : unsigned char {
    jump,    ///< Call @c target with the operands.
    branch,  ///< Call @c target, or @c when_nil if the one operand is `nil`.
    perform, ///< Apply @c op to the operands, a serious term, and call
             ///< @c target with the result.
};

/// The label of the continuation that the function body itself was given.
/// Calling it with a value returns from the body.
inline constexpr int cps_return = -1;

/// A continuation. Its label is its position in the form.
struct cps_continuation {
    int first_parameter{};     ///< Parameters are consecutive names.
    int parameter_count{};     ///< How many.
    int scope{-1};             ///< The continuation it is defined in, or -1.
    int body{};                ///< The function body it belongs to.
    cps_entry entry{};         ///< How it may be entered.
    int first_binding{};       ///< Its first binding.
    int binding_count{};       ///< How many.
    cps_end end{};             ///< What it does then.
    cl::eval::builtin_op op{}; ///< For @c perform.
    int operand_end{};         ///< One past the last node of the operands.
    int operand_count{};       ///< How many operands.
    int target{cps_return};    ///< A label; see @ref cps_end.
    int when_nil{cps_return};  ///< A label, for @c branch.

    // HIDDEN FRIEND
    friend constexpr auto operator==(cps_continuation const &,
                                     cps_continuation const &)
        -> bool = default;
};

/// A program as the conversion makes it. Execution begins with the
/// continuation labelled 0.
struct cps_form {
    std::vector<cps_expression> expressions{};     ///< Every trivial term.
    std::vector<cps_binding> bindings{};           ///< Every binding.
    std::vector<cps_continuation> continuations{}; ///< By label.
    std::vector<char> text{};                      ///< A null after each.
    std::vector<cl::eval::bignum_digit> digits{};  ///< For bignums.
    int names{};                        ///< Names are the numbers below this.
    cl::eval::standard_symbols known{}; ///< `NIL` and `T`.
};

/// A form as a constant, with its parts in static storage.
///
/// Every part is of a structural type, so `std::define_static_array` can put
/// it there, but the form as a whole is never a template argument.
struct cps_form_constant {
    std::span<cps_expression const> expressions{};
    std::span<cps_binding const> bindings{};
    std::span<cps_continuation const> continuations{};
    std::span<char const> text{};
    std::span<cl::eval::bignum_digit const> digits{};
    int names{};
    cl::eval::standard_symbols known{};

    /// The form again.
    [[nodiscard]] constexpr auto load() const -> cps_form;
};

/// The last nodes of the @p count terms that end just before @p end, in
/// order. The terms are next to one another.
/// @pre those terms are well formed
[[nodiscard]] constexpr auto operand_roots(cps_form const &form, int end,
                                           int count) -> std::vector<int>;

/// Folds the trivial term whose last node is @p root.
///
/// @p algebra is called as `algebra(index, node, operands)` with the results
/// for the node's operands, each node after its operands.
/// @pre the term is well formed
template <class Result, class Algebra>
[[nodiscard]] constexpr auto fold_expression(cps_form const &form, int root,
                                             Algebra algebra) -> Result;

/// The characters of a @c string or the message of a @c signal.
[[nodiscard]] constexpr auto text_of(cps_form const &form,
                                     cps_expression const &node)
    -> std::string_view;

/// The digits of a @c bignum.
[[nodiscard]] constexpr auto digits_of(cps_form const &form,
                                       cps_expression const &node)
    -> std::span<cl::eval::bignum_digit const>;

/// The labels that a continuation can call: one or two, or none that is a
/// label of this form if it returns.
[[nodiscard]] constexpr auto called_by(cps_continuation const &from)
    -> std::vector<int>;

/// Writes @p form as text, one line for each binding and each end.
///
/// @code
/// k0():
///   perform (CAR NIL) k1
/// k1(v0) direct:
///   return (NULL v0)
/// @endcode
///
/// @param symbols Names the symbols of the program.
template <class Symbols>
[[nodiscard]] constexpr auto print_form(cps_form const &form,
                                        Symbols const &symbols) -> std::string;

namespace detail {

/// The name under which @p op is installed.
[[nodiscard]] constexpr auto builtin_name(cl::eval::builtin_op op)
    -> std::string_view;

/// One node of a trivial term as text.
template <class Symbols>
[[nodiscard]] constexpr auto
print_node(cps_form const &form, Symbols const &symbols,
           cps_expression const &node, std::span<std::string const> operands)
    -> std::string;

/// @p parts, each after a space.
[[nodiscard]] constexpr auto join_operands(std::span<std::string const> parts)
    -> std::string;

} // namespace detail

} // namespace smd::cps

constexpr auto smd::cps::cps_form_constant::load() const -> cps_form {
    return {{std::from_range, expressions},
            {std::from_range, bindings},
            {std::from_range, continuations},
            {std::from_range, text},
            {std::from_range, digits},
            names,
            known};
}

constexpr auto smd::cps::operand_roots(cps_form const &form, int end, int count)
    -> std::vector<int> {
    std::vector<int> roots(static_cast<std::size_t>(count));
    // Each term ends where the one after it begins.
    std::ranges::for_each(roots | std::views::reverse, [&](int &root) {
        root = end - 1;
        end -= form.expressions[static_cast<std::size_t>(root)].size;
    });
    return roots;
}

template <class Result, class Algebra>
constexpr auto smd::cps::fold_expression(cps_form const &form, int root,
                                         Algebra algebra) -> Result {
    int const size = form.expressions[static_cast<std::size_t>(root)].size;
    // The results that no node has used yet.
    std::vector<Result> done;
    std::ranges::for_each(
        std::views::iota(root + 1 - size, root + 1), [&](int index) {
            cps_expression const &node =
                form.expressions[static_cast<std::size_t>(index)];
            auto const operands = done.end() - node.count;
            Result made = std::invoke(
                algebra, index, node,
                std::span<Result const>{done.data() + (operands - done.begin()),
                                        static_cast<std::size_t>(node.count)});
            done.erase(operands, done.end());
            done.push_back(std::move(made));
        });
    return std::move(done.back());
}

constexpr auto smd::cps::text_of(cps_form const &form,
                                 cps_expression const &node)
    -> std::string_view {
    return std::string_view{form.text.data(), form.text.size()}.substr(
        static_cast<std::size_t>(node.first),
        static_cast<std::size_t>(node.second));
}

constexpr auto smd::cps::digits_of(cps_form const &form,
                                   cps_expression const &node)
    -> std::span<cl::eval::bignum_digit const> {
    return std::span{form.digits}.subspan(
        static_cast<std::size_t>(node.first),
        static_cast<std::size_t>(node.second));
}

constexpr auto smd::cps::called_by(cps_continuation const &from)
    -> std::vector<int> {
    std::vector<int> labels{from.target};
    if (from.end == cps_end::branch) {
        labels.push_back(from.when_nil);
    }
    std::erase(labels, cps_return);
    return labels;
}

constexpr auto smd::cps::detail::builtin_name(cl::eval::builtin_op op)
    -> std::string_view {
    return std::ranges::find(cl::eval::builtins, op,
                             &cl::eval::builtin_entry::op)
        ->name;
}

constexpr auto
smd::cps::detail::join_operands(std::span<std::string const> parts)
    -> std::string {
    return std::ranges::fold_left(
        parts, std::string{}, [](std::string text, std::string const &part) {
            return std::move(text) + ' ' + part;
        });
}

template <class Symbols>
constexpr auto
smd::cps::detail::print_node(cps_form const &form, Symbols const &symbols,
                             cps_expression const &node,
                             std::span<std::string const> operands)
    -> std::string {
    using enum cps_expression_kind;
    switch (node.kind) {
    case fixnum:
        return to_decimal(node.first);
    case character:
        return std::string{"#\\"} + static_cast<char>(node.first);
    case symbol: {
        cl::symbol::symbol_id const id{node.first};
        return (id == form.known.nil || id == form.known.t ? "" : "'") +
               std::string{symbols.name(id)};
    }
    case single_float:
        return "(single-float" +
               join_operands(std::array{to_decimal(node.first)}) + ')';
    case double_float:
        return "(double-float" +
               join_operands(std::array{to_decimal(node.first),
                                        to_decimal(node.second)}) +
               ')';
    case string:
        return '"' + std::string{text_of(form, node)} + '"';
    case bignum:
        return cl::eval::bignum::from_digits(node.negative,
                                             digits_of(form, node))
            .decimal();
    case ratio:
        return operands[0] + '/' + operands[1];
    case name:
        return 'v' + to_decimal(node.first);
    case apply:
        return '(' + std::string{builtin_name(node.op)} +
               join_operands(operands) + ')';
    case choose:
        return "(if" + join_operands(operands) + ')';
    case bind:
        return "(let (v" + to_decimal(node.first) + ' ' + operands[0] + ") " +
               operands[1] + ')';
    case signal:
        return "(signal \"" + std::string{text_of(form, node)} + "\")";
    }
    std::unreachable();
}

template <class Symbols>
constexpr auto smd::cps::print_form(cps_form const &form,
                                    Symbols const &symbols) -> std::string {
    auto const term = [&](int root) {
        return fold_expression<std::string>(
            form, root,
            [&](int, cps_expression const &node,
                std::span<std::string const> operands) {
                return detail::print_node(form, symbols, node, operands);
            });
    };
    auto const label = [](int target) {
        return target == cps_return ? std::string{"return"}
                                    : 'k' + detail::to_decimal(target);
    };
    std::string text;
    std::ranges::for_each(
        form.continuations, [&, at = 0](cps_continuation const &k) mutable {
            text += label(at) + '(';
            std::ranges::for_each(
                std::views::iota(0, k.parameter_count), [&](int position) {
                    text += (position == 0 ? "v" : " v") +
                            detail::to_decimal(k.first_parameter + position);
                });
            text += ')';
            // Nothing calls the first one.
            text += at == 0                        ? ""
                    : k.entry == cps_entry::direct ? " direct"
                                                   : " erased";
            text += ":\n";
            ++at;
            std::ranges::for_each(
                form.bindings | std::views::drop(k.first_binding) |
                    std::views::take(k.binding_count),
                [&](cps_binding binding) {
                    text += "  v" + detail::to_decimal(binding.name) + " = " +
                            term(binding.expression) + '\n';
                });
            std::vector<std::string> operands;
            std::ranges::transform(
                operand_roots(form, k.operand_end, k.operand_count),
                std::back_inserter(operands), term);
            auto const given = detail::join_operands(operands);
            switch (k.end) {
            case cps_end::jump:
                text += "  " + label(k.target) + given;
                break;
            case cps_end::branch:
                text += "  if" + given + ' ' + label(k.target) + ' ' +
                        label(k.when_nil);
                break;
            case cps_end::perform:
                text += "  perform (" +
                        std::string{detail::builtin_name(k.op)} + given + ") " +
                        label(k.target);
                break;
            }
            text += '\n';
        });
    return text;
}

#endif
