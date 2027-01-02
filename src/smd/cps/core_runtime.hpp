// src/smd/cps/core_runtime.hpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CORE_RUNTIME_HPP
#define SRC_SMD_CPS_CORE_RUNTIME_HPP

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>

#include <beman/execution/execution.hpp>

#include <concepts>
#include <optional>
#include <ranges>
#include <string_view>
#include <utility>

/// What a compiled Common Lisp program needs while it runs.
///
/// Values are `eval::value`, and the builtins are the ones the machine
/// calls. Nothing here knows about the reader, the core tree or the plan, so
/// an executable that only runs compiled programs links none of them.
namespace smd::cps {

/// The environment query for the heap a program allocates in.
///
/// The heap belongs to whoever runs the program, because a result can be a
/// handle into it and the operation state is gone when the result is read.
/// The query gives a pointer to it.
struct get_heap_t {
    /// Asks @p env for the heap.
    template <class Env>
        requires requires(Env const &env, get_heap_t self) {
            { *env.query(self) } noexcept;
        }
    constexpr auto operator()(Env const &env) const noexcept -> auto &;

    /// Says that this query passes through adaptors.
    constexpr auto
    query(beman::execution::forwarding_query_t const &) const noexcept -> bool;
};

/// The query object.
inline constexpr get_heap_t get_heap{};

/// An environment that supplies a heap.
template <class Env>
concept supplies_heap = std::invocable<get_heap_t const &, Env const &>;

/// An environment holding nothing but a heap.
template <class Heap>
struct heap_environment {
    Heap *heap{}; ///< The heap supplied.

    /// Answers @ref get_heap.
    [[nodiscard]] constexpr auto query(get_heap_t) const noexcept -> Heap *;
};

/// A heap of the size that the machine has by default.
using default_heap = cl::eval::heap<1024, 512, 32, 128, 32>;

/// The ways a compiled program can complete.
using core_completions = beman::execution::completion_signatures<
    beman::execution::set_value_t(cl::eval::value),
    beman::execution::set_error_t(cl::foundation::parse_error)>;

/// The arguments of a builtin where they already are, in a frame.
///
/// The builtins count arguments with an `int`, as the containers of `cl` do,
/// so `std::span` will not serve.
class argument_view : public std::ranges::view_interface<argument_view> {
  public:
    constexpr argument_view() = default;

    /// Views the @p count values from @p first.
    constexpr argument_view(cl::eval::value const *first, int count);

    [[nodiscard]] constexpr auto begin() const -> cl::eval::value const *;
    [[nodiscard]] constexpr auto end() const -> cl::eval::value const *;
    [[nodiscard]] constexpr auto size() const -> int;

  private:
    cl::eval::value const *first_{};
    int count_{};
};

/// The message of an error, if there was one.
///
/// Null does not stand for no error. GCC does not take the address of a string
/// literal to differ from null in a constant expression when it sanitizes
/// undefined behavior, and a program that signals would have no constant
/// result.
using diagnostic = std::optional<char const *>;

/// Whether two programs completed alike.
///
/// This is `==` without a test for a null message, for the reason given for
/// `diagnostic`.
/// @pre The message of an error is not null.
constexpr auto same_outcome(cl::eval::outcome const &lhs,
                            cl::eval::outcome const &rhs) -> bool;

/// Applies @p op to the @p count values from @p place, and leaves the result
/// in @p place.
/// @return The diagnostic if @p op signaled.
template <class Heap>
constexpr auto apply_in_place(cl::eval::builtin_op op, cl::eval::value *place,
                              int count, Heap &heap,
                              cl::eval::standard_symbols known) noexcept
    -> diagnostic;

/// Leaves the object @p made in @p place.
/// @return The diagnostic if there is none, because the heap is full.
constexpr auto
store_object(cl::eval::value *place,
             cl::foundation::result<cl::eval::value> const &made) noexcept
    -> diagnostic;

/// A receiver that records how it is completed.
///
/// @tparam Env The environment it offers to the program.
template <class Env>
struct outcome_receiver {
    using receiver_concept = beman::execution::receiver_tag;

    std::optional<cl::eval::outcome> *result; ///< Where the outcome goes.
    [[no_unique_address]] Env env;            ///< What the program can query.

    constexpr auto set_value(cl::eval::value value) && noexcept -> void;
    constexpr auto set_error(cl::foundation::parse_error error) && noexcept
        -> void;
    [[nodiscard]] constexpr auto get_env() const noexcept -> Env;
};

/// Runs @p program with @p heap as its heap and returns how it completed.
///
/// Usable in a constant expression, unlike `sync_wait`. The program must
/// complete before `start` returns; the result is empty if it did not.
template <class Program, class Heap>
[[nodiscard]] constexpr auto run_core_program(Program program, Heap &heap)
    -> std::optional<cl::eval::outcome>;

namespace detail {

/// Completes @p receiver with @p result.
template <class Receiver>
constexpr auto complete_value(Receiver &&receiver,
                              cl::eval::value result) noexcept -> void;

/// Completes @p receiver with @p error.
template <class Receiver>
constexpr auto complete_error(Receiver &&receiver,
                              cl::foundation::parse_error error) noexcept
    -> void;

} // namespace detail

} // namespace smd::cps

template <class Env>
    requires requires(Env const &env, smd::cps::get_heap_t self) {
        { *env.query(self) } noexcept;
    }
constexpr auto smd::cps::get_heap_t::operator()(Env const &env) const noexcept
    -> auto & {
    return *env.query(*this);
}

constexpr auto smd::cps::get_heap_t::query(
    beman::execution::forwarding_query_t const &) const noexcept -> bool {
    return true;
}

template <class Heap>
constexpr auto
smd::cps::heap_environment<Heap>::query(get_heap_t) const noexcept -> Heap * {
    return heap;
}

constexpr smd::cps::argument_view::argument_view(cl::eval::value const *first,
                                                 int count)
    : first_{first}, count_{count} {}

constexpr auto smd::cps::argument_view::begin() const
    -> cl::eval::value const * {
    return first_;
}

constexpr auto smd::cps::argument_view::end() const -> cl::eval::value const * {
    return first_ + count_;
}

constexpr auto smd::cps::argument_view::size() const -> int { return count_; }

constexpr auto smd::cps::same_outcome(cl::eval::outcome const &lhs,
                                      cl::eval::outcome const &rhs) -> bool {
    if (lhs.is_error() && rhs.is_error()) {
        auto const &left = lhs.as_error();
        auto const &right = rhs.as_error();
        return left.where == right.where && std::string_view{left.message} ==
                                                std::string_view{right.message};
    }
    return lhs.is_error() == rhs.is_error() && lhs == rhs;
}

template <class Heap>
constexpr auto
smd::cps::apply_in_place(cl::eval::builtin_op op, cl::eval::value *place,
                         int count, Heap &heap,
                         cl::eval::standard_symbols known) noexcept
    -> diagnostic {
    auto const how =
        cl::eval::apply_builtin(op, argument_view{place, count}, heap, known);
    if (how.is_error()) {
        return how.as_error().message;
    }
    *place = how.as_value();
    return std::nullopt;
}

constexpr auto smd::cps::store_object(
    cl::eval::value *place,
    cl::foundation::result<cl::eval::value> const &made) noexcept
    -> diagnostic {
    if (!made.has_value()) {
        return made.error().message;
    }
    *place = made.value();
    return std::nullopt;
}

template <class Env>
constexpr auto
smd::cps::outcome_receiver<Env>::set_value(cl::eval::value value) && noexcept
    -> void {
    result->emplace(value);
}

template <class Env>
constexpr auto smd::cps::outcome_receiver<Env>::set_error(
    cl::foundation::parse_error error) && noexcept -> void {
    result->emplace(error);
}

template <class Env>
constexpr auto smd::cps::outcome_receiver<Env>::get_env() const noexcept
    -> Env {
    return env;
}

template <class Program, class Heap>
constexpr auto smd::cps::run_core_program(Program program, Heap &heap)
    -> std::optional<cl::eval::outcome> {
    std::optional<cl::eval::outcome> result;
    auto operation = std::move(program).connect(
        outcome_receiver<heap_environment<Heap>>{&result, {&heap}});
    operation.start();
    return result;
}

template <class Receiver>
constexpr auto smd::cps::detail::complete_value(Receiver &&receiver,
                                                cl::eval::value result) noexcept
    -> void {
    if constexpr (requires {
                      std::forward<Receiver>(receiver).set_value(result);
                  }) {
        std::forward<Receiver>(receiver).set_value(result);
    } else {
        beman::execution::set_value(std::forward<Receiver>(receiver), result);
    }
}

template <class Receiver>
constexpr auto smd::cps::detail::complete_error(
    Receiver &&receiver, cl::foundation::parse_error error) noexcept -> void {
    if constexpr (requires {
                      std::forward<Receiver>(receiver).set_error(error);
                  }) {
        std::forward<Receiver>(receiver).set_error(error);
    } else {
        beman::execution::set_error(std::forward<Receiver>(receiver), error);
    }
}

#endif
