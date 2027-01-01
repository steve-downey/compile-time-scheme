// src/smd/cps/evaluate_cps.hpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_EVALUATE_CPS_HPP
#define SRC_SMD_CPS_EVALUATE_CPS_HPP

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cps/core_runtime.hpp>
#include <smd/cps/cps_form.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

/// An interpreter for @ref cps_form, so that the conversion can be tested
/// with no encoding at all.
///
/// It is support for tests. It shares the builtins and the heap with the
/// encoders, and nothing of how they lay a program out.
namespace smd::cps {

/// Runs @p form with @p heap as its heap, calling at most @p budget
/// continuations.
/// @return How it completed. The message of an error can belong to @p form.
/// @pre `check_cps` finds nothing wrong with @p form
template <class Heap>
[[nodiscard]] constexpr auto evaluate_cps(cps_form const &form, Heap &heap,
                                          int budget = 1 << 20)
    -> cl::eval::outcome;

namespace detail {

/// The state of a form that is being interpreted.
template <class Heap>
class cps_interpreter {
  public:
    constexpr cps_interpreter(cps_form const &form, Heap &heap);

    /// Runs the current continuation and goes on to the one it calls.
    /// @return Whether there is one.
    constexpr auto step() -> bool;

    /// How the program completed, once there is no next continuation.
    [[nodiscard]] constexpr auto result() const -> cl::eval::outcome;

  private:
    /// A value, or nothing if the program has signaled.
    using maybe_value = std::optional<cl::eval::value>;

    /// Evaluates the trivial term that ends at @p root.
    ///
    /// This recurses, as a term is evaluated by need: only one arm of a
    /// conditional is. A compiled program does not work this way.
    constexpr auto evaluate(int root) -> maybe_value;

    /// Evaluates @p count terms that end before @p end, in order.
    constexpr auto evaluate_all(int end, int count)
        -> std::optional<std::vector<cl::eval::value>>;

    /// Applies @p op to @p arguments.
    constexpr auto apply(cl::eval::builtin_op op,
                         std::vector<cl::eval::value> arguments) -> maybe_value;

    /// Keeps the first message, and gives no value.
    constexpr auto fail(char const *message) -> maybe_value;

    /// Calls @p target with @p arguments.
    constexpr auto call(int target,
                        std::vector<cl::eval::value> const &arguments) -> bool;

    cps_form const &form_;
    Heap &heap_;
    int label_{};
    std::vector<cl::eval::value> names_;
    std::optional<cl::eval::outcome> result_;
};

} // namespace detail

} // namespace smd::cps

template <class Heap>
constexpr smd::cps::detail::cps_interpreter<Heap>::cps_interpreter(
    cps_form const &form, Heap &heap)
    : form_{form}, heap_{heap}, names_(static_cast<std::size_t>(form.names)) {}

template <class Heap>
constexpr auto smd::cps::detail::cps_interpreter<Heap>::result() const
    -> cl::eval::outcome {
    return result_.value_or(cl::eval::outcome{
        cl::foundation::parse_error{{}, "the budget is spent"}});
}

template <class Heap>
constexpr auto
smd::cps::detail::cps_interpreter<Heap>::fail(char const *message)
    -> maybe_value {
    result_ = cl::foundation::parse_error{{}, message};
    return std::nullopt;
}

template <class Heap>
constexpr auto smd::cps::detail::cps_interpreter<Heap>::apply(
    cl::eval::builtin_op op, std::vector<cl::eval::value> arguments)
    -> maybe_value {
    int const count = static_cast<int>(arguments.size());
    // The result of a call without arguments needs somewhere to go.
    arguments.resize(std::max<std::size_t>(arguments.size(), 1));
    auto const signaled =
        apply_in_place(op, arguments.data(), count, heap_, form_.known);
    return signaled ? fail(*signaled) : maybe_value{arguments.front()};
}

template <class Heap>
constexpr auto smd::cps::detail::cps_interpreter<Heap>::evaluate_all(int end,
                                                                     int count)
    -> std::optional<std::vector<cl::eval::value>> {
    std::vector<cl::eval::value> values;
    bool const complete =
        std::ranges::all_of(operand_roots(form_, end, count), [&](int root) {
            auto const value = evaluate(root);
            if (value) {
                values.push_back(*value);
            }
            return value.has_value();
        });
    return complete ? std::optional{std::move(values)} : std::nullopt;
}

template <class Heap>
constexpr auto smd::cps::detail::cps_interpreter<Heap>::evaluate(int root)
    -> maybe_value {
    using enum cps_expression_kind;
    auto const &node = form_.expressions[static_cast<std::size_t>(root)];
    auto const made_in_heap = [&](auto const &made) -> maybe_value {
        cl::eval::value place;
        auto const signaled = store_object(&place, made);
        return signaled ? fail(*signaled) : maybe_value{place};
    };
    switch (node.kind) {
    case fixnum:
        return cl::eval::value_fixnum{node.first};
    case character:
        return cl::eval::value_character{static_cast<char>(node.first)};
    case symbol:
        return cl::eval::symbol_value(cl::symbol::symbol_id{node.first});
    case single_float:
        return cl::eval::value_single_float{
            static_cast<std::uint32_t>(node.first)};
    case double_float:
        return cl::eval::value_double_float{
            static_cast<std::uint32_t>(node.first),
            static_cast<std::uint32_t>(node.second)};
    case string:
        return made_in_heap(heap_.make_string(text_of(form_, node)));
    case bignum:
        return made_in_heap(
            heap_.make_bignum(node.negative, digits_of(form_, node)));
    case name:
        return names_[static_cast<std::size_t>(node.first)];
    case signal:
        // The form has a null after every message.
        return fail(form_.text.data() + node.first);
    case ratio:
    case apply: {
        auto arguments = evaluate_all(root, node.count);
        return arguments ? this->apply(node.kind == ratio
                                           ? cl::eval::builtin_op::divide
                                           : node.op,
                                       std::move(*arguments))
                         : std::nullopt;
    }
    case choose: {
        auto const operands = operand_roots(form_, root, 3);
        auto const test = evaluate(operands[0]);
        return test ? evaluate(cl::eval::is_false(*test, form_.known)
                                   ? operands[2]
                                   : operands[1])
                    : std::nullopt;
    }
    case bind: {
        auto const operands = operand_roots(form_, root, 2);
        auto const value = evaluate(operands[0]);
        if (!value) {
            return std::nullopt;
        }
        names_[static_cast<std::size_t>(node.first)] = *value;
        return evaluate(operands[1]);
    }
    }
    std::unreachable();
}

template <class Heap>
constexpr auto smd::cps::detail::cps_interpreter<Heap>::call(
    int target, std::vector<cl::eval::value> const &arguments) -> bool {
    if (target == cps_return) {
        result_ = cl::eval::outcome{arguments.front()};
        return false;
    }
    auto const &next = form_.continuations[static_cast<std::size_t>(target)];
    std::ranges::copy(arguments, names_.begin() + next.first_parameter);
    label_ = target;
    return true;
}

template <class Heap>
constexpr auto smd::cps::detail::cps_interpreter<Heap>::step() -> bool {
    auto const &k = form_.continuations[static_cast<std::size_t>(label_)];
    bool const bound = std::ranges::all_of(
        form_.bindings | std::views::drop(k.first_binding) |
            std::views::take(k.binding_count),
        [&](cps_binding binding) {
            auto const value = evaluate(binding.expression);
            if (value) {
                names_[static_cast<std::size_t>(binding.name)] = *value;
            }
            return value.has_value();
        });
    if (!bound) {
        return false;
    }
    auto const operands = evaluate_all(k.operand_end, k.operand_count);
    if (!operands) {
        return false;
    }
    switch (k.end) {
    case cps_end::jump:
        return call(k.target, *operands);
    case cps_end::branch:
        return call(cl::eval::is_false(operands->front(), form_.known)
                        ? k.when_nil
                        : k.target,
                    {});
    case cps_end::perform: {
        auto const value = this->apply(k.op, *operands);
        return value && call(k.target, {*value});
    }
    }
    std::unreachable();
}

template <class Heap>
constexpr auto smd::cps::evaluate_cps(cps_form const &form, Heap &heap,
                                      int budget) -> cl::eval::outcome {
    detail::cps_interpreter<Heap> running{form, heap};
    (void)cl::foundation::trampoline(running, budget, [](auto &state) {
        return state.step() ? cl::foundation::step_status::running
                            : cl::foundation::step_status::done;
    });
    return running.result();
}

#endif
