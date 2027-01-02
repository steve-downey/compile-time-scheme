// src/smd/cps/instructions.hpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_INSTRUCTIONS_HPP
#define SRC_SMD_CPS_INSTRUCTIONS_HPP

#include <smd/cps/operation.hpp>

#include <beman/execution/execution.hpp>

#include <concepts>
#include <type_traits>
#include <utility>

/// The instruction set: the sender types a compiled program is made of.
///
/// Each is an empty class that models `sender`. Beman's customisation points
/// are not `constexpr` at the vendored revision, so these types connect,
/// start and complete one another through `constexpr` member functions, and
/// fall back to the customisation point only for a receiver whose members
/// are not accessible. The same types therefore run in a constant expression
/// and under Beman's algorithms at runtime.
namespace smd::cps {

/// The environment query for the value of the free variable `x`.
///
/// It is a forwarding query, because Beman's algorithms put a filtering
/// environment between a sender and its eventual receiver, and that filter
/// deletes every query that does not say it may be forwarded.
struct get_x_t {
    /// Asks @p env for the variable's value.
    template <class Env>
        requires requires(Env const &env, get_x_t self) {
            { env.query(self) } noexcept -> std::convertible_to<int>;
        }
    constexpr auto operator()(Env const &env) const noexcept -> int;

    /// Says that this query passes through adaptors.
    constexpr auto
    query(beman::execution::forwarding_query_t const &) const noexcept -> bool;
};

/// The query object.
inline constexpr get_x_t get_x{};

/// An environment that supplies a value for `x`.
template <class Env>
concept supplies_x = std::invocable<get_x_t const &, Env const &>;

/// An environment holding nothing but a value for `x`.
struct x_environment {
    int value{}; ///< The value supplied.

    /// Answers @ref get_x.
    [[nodiscard]] constexpr auto query(get_x_t) const noexcept -> int;
};

namespace detail {

/// Completes @p receiver with @p value.
template <class Receiver>
constexpr auto complete(Receiver &&receiver, int value) noexcept -> void;

/// The environment of @p receiver.
template <class Receiver>
[[nodiscard]] constexpr auto environment_of(Receiver const &receiver) noexcept;

/// The one way every instruction completes.
using int_completion =
    beman::execution::completion_signatures<beman::execution::set_value_t(int)>;

/// @p Sender can say how it completes in the environment @p Env.
template <class Sender, class... Env>
concept completes_in =
    requires { Sender::template get_completion_signatures<Sender, Env...>(); };

} // namespace detail

/// Completes with the constant @p Value.
template <int Value>
struct literal {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    struct state;

    /// How this sender completes, in any environment.
    template <class Self, class... Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> detail::int_completion;

    /// Binds this sender to its continuation.
    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> state<Receiver>;
};

/// Completes with the value its receiver's environment supplies for `x`.
struct variable {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    struct state;

    /// How this sender completes. There is no answer without an environment
    /// that supplies `x`, which makes a program with a free variable a
    /// dependent sender.
    template <class Self, supplies_x Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> detail::int_completion;

    /// Binds this sender to its continuation.
    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> state<Receiver>;
};

/// Runs @p Lhs, then @p Rhs, and completes with @p Op of their results.
template <operation Op, class Lhs, class Rhs>
struct binary {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    class state;

    /// How this sender completes: only where both operands do.
    template <class Self, class... Env>
        requires detail::completes_in<Lhs, Env...> &&
                 detail::completes_in<Rhs, Env...>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> detail::int_completion;

    /// Binds this sender to its continuation.
    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> state<Receiver>;
};

/// The operation state of a @ref literal.
template <int Value>
template <class Receiver>
struct literal<Value>::state {
    using operation_state_concept = beman::execution::operation_state_tag;

    Receiver receiver; ///< The continuation.

    constexpr auto start() & noexcept -> void;
};

/// The operation state of a @ref variable.
template <class Receiver>
struct variable::state {
    using operation_state_concept = beman::execution::operation_state_tag;

    Receiver receiver; ///< The continuation.

    constexpr auto start() & noexcept -> void;
};

/// The operation state of a @ref binary.
///
/// The operands' operation states point back into this one, so it is
/// immovable and is built in place by guaranteed elision.
template <operation Op, class Lhs, class Rhs>
template <class Receiver>
class binary<Op, Lhs, Rhs>::state {
    using environment =
        decltype(detail::environment_of(std::declval<Receiver const &>()));

    /// The continuation of the left operand: run the right one.
    struct lhs_receiver {
        using receiver_concept = beman::execution::receiver_tag;
        state *self;
        constexpr auto set_value(int value) && noexcept -> void;
        [[nodiscard]] constexpr auto get_env() const noexcept -> environment;
    };

    /// The continuation of the right operand: combine and return.
    struct rhs_receiver {
        using receiver_concept = beman::execution::receiver_tag;
        state *self;
        constexpr auto set_value(int value) && noexcept -> void;
        [[nodiscard]] constexpr auto get_env() const noexcept -> environment;
    };

  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    constexpr explicit state(Receiver receiver);
    state(state &&) = delete;

    constexpr auto start() & noexcept -> void;

  private:
    Receiver receiver_;
    int lhs_value_ = 0;
    typename Lhs::template state<lhs_receiver> lhs_;
    typename Rhs::template state<rhs_receiver> rhs_;
};

} // namespace smd::cps

template <class Env>
    requires requires(Env const &env, smd::cps::get_x_t self) {
        { env.query(self) } noexcept -> std::convertible_to<int>;
    }
constexpr auto smd::cps::get_x_t::operator()(Env const &env) const noexcept
    -> int {
    return env.query(*this);
}

constexpr auto smd::cps::get_x_t::query(
    beman::execution::forwarding_query_t const &) const noexcept -> bool {
    return true;
}

constexpr auto smd::cps::x_environment::query(get_x_t) const noexcept -> int {
    return value;
}

template <class Receiver>
constexpr auto smd::cps::detail::complete(Receiver &&receiver,
                                          int value) noexcept -> void {
    if constexpr (requires {
                      std::forward<Receiver>(receiver).set_value(value);
                  }) {
        std::forward<Receiver>(receiver).set_value(value);
    } else {
        beman::execution::set_value(std::forward<Receiver>(receiver), value);
    }
}

template <class Receiver>
constexpr auto
smd::cps::detail::environment_of(Receiver const &receiver) noexcept {
    if constexpr (requires { receiver.get_env(); }) {
        return receiver.get_env();
    } else {
        return beman::execution::get_env(receiver);
    }
}

template <int Value>
template <class Self, class... Env>
consteval auto smd::cps::literal<Value>::get_completion_signatures()
    -> detail::int_completion {
    return {};
}

template <int Value>
template <class Receiver>
constexpr auto smd::cps::literal<Value>::connect(Receiver receiver) const
    -> state<Receiver> {
    return {std::move(receiver)};
}

template <int Value>
template <class Receiver>
constexpr auto smd::cps::literal<Value>::state<Receiver>::start() & noexcept
    -> void {
    detail::complete(std::move(receiver), Value);
}

template <class Self, smd::cps::supplies_x Env>
consteval auto smd::cps::variable::get_completion_signatures()
    -> detail::int_completion {
    return {};
}

template <class Receiver>
constexpr auto smd::cps::variable::connect(Receiver receiver) const
    -> state<Receiver> {
    return {std::move(receiver)};
}

template <class Receiver>
constexpr auto smd::cps::variable::state<Receiver>::start() & noexcept -> void {
    int const value = get_x(detail::environment_of(receiver));
    detail::complete(std::move(receiver), value);
}

template <smd::cps::operation Op, class Lhs, class Rhs>
template <class Self, class... Env>
    requires smd::cps::detail::completes_in<Lhs, Env...> &&
             smd::cps::detail::completes_in<Rhs, Env...>
consteval auto smd::cps::binary<Op, Lhs, Rhs>::get_completion_signatures()
    -> detail::int_completion {
    return {};
}

template <smd::cps::operation Op, class Lhs, class Rhs>
template <class Receiver>
constexpr auto smd::cps::binary<Op, Lhs, Rhs>::connect(Receiver receiver) const
    -> state<Receiver> {
    return state<Receiver>{std::move(receiver)};
}

template <smd::cps::operation Op, class Lhs, class Rhs>
template <class Receiver>
constexpr auto
smd::cps::binary<Op, Lhs, Rhs>::state<Receiver>::lhs_receiver::set_value(
    int value) && noexcept -> void {
    self->lhs_value_ = value;
    self->rhs_.start();
}

template <smd::cps::operation Op, class Lhs, class Rhs>
template <class Receiver>
constexpr auto
smd::cps::binary<Op, Lhs, Rhs>::state<Receiver>::lhs_receiver::get_env()
    const noexcept -> environment {
    return detail::environment_of(self->receiver_);
}

template <smd::cps::operation Op, class Lhs, class Rhs>
template <class Receiver>
constexpr auto
smd::cps::binary<Op, Lhs, Rhs>::state<Receiver>::rhs_receiver::set_value(
    int value) && noexcept -> void {
    detail::complete(std::move(self->receiver_),
                     apply_operation(Op, self->lhs_value_, value));
}

template <smd::cps::operation Op, class Lhs, class Rhs>
template <class Receiver>
constexpr auto
smd::cps::binary<Op, Lhs, Rhs>::state<Receiver>::rhs_receiver::get_env()
    const noexcept -> environment {
    return detail::environment_of(self->receiver_);
}

template <smd::cps::operation Op, class Lhs, class Rhs>
template <class Receiver>
constexpr smd::cps::binary<Op, Lhs, Rhs>::state<Receiver>::state(
    Receiver receiver)
    : receiver_{std::move(receiver)}, lhs_{Lhs{}.connect(lhs_receiver{this})},
      rhs_{Rhs{}.connect(rhs_receiver{this})} {}

template <smd::cps::operation Op, class Lhs, class Rhs>
template <class Receiver>
constexpr auto
smd::cps::binary<Op, Lhs, Rhs>::state<Receiver>::start() & noexcept -> void {
    lhs_.start();
}

#endif
