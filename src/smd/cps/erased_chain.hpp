// src/smd/cps/erased_chain.hpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_ERASED_CHAIN_HPP
#define SRC_SMD_CPS_ERASED_CHAIN_HPP

#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/linear_program.hpp>

#include <beman/execution/execution.hpp>

#include <array>
#include <optional>
#include <type_traits>
#include <utility>

/// A straight line of serious terms in which every term is a sender and every
/// continuation an erased receiver.
///
/// It computes what `(! (! ... n))` does in <smd/cps/linear_program.hpp>, and
/// is there to be measured beside it: this is erasure below the function.
namespace smd::cps {

/// One serious term, as a sender: it completes at once with its operand.
struct performed {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    struct state;

    int operand; ///< The value to complete with.

    template <class Self, class... Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> detail::int_completion;

    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> state<Receiver>;
};

/// The operation state of a @ref performed.
template <class Receiver>
struct performed::state {
    using operation_state_concept = beman::execution::operation_state_tag;

    int operand;
    Receiver receiver;

    constexpr auto start() & noexcept -> void;
};

/// @p Terms serious terms, one after another.
///
/// With @ref chain::loop a continuation that runs before `start` has returned
/// leaves its value and its successor in the frame and returns, and the loop
/// that called `start` goes on from there. That handshake is for one thread:
/// a term that can complete on another would need the flag to be atomic.
template <int Terms, chain Chain>
struct erased_chain {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    class state;

    int operand; ///< The value the first term is given.

    template <class Self, class... Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> detail::int_completion;

    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> state<Receiver>;
};

/// The frame of an @ref erased_chain.
///
/// All its terms have one operation state type, because the receiver they are
/// connected to does not say where it leads.
template <int Terms, chain Chain>
template <class Receiver>
class erased_chain<Terms, Chain>::state
    : public continuation_frame<beman::execution::env<>> {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    constexpr state(int operand, Receiver receiver);
    state(state &&) = delete;

    constexpr auto start() & noexcept -> void;

  private:
    using environment = beman::execution::env<>;
    using step_code = auto (*)(state *) noexcept -> bool;

    /// The continuation of the term at @p Index.
    template <int Index>
    struct after {
        using receiver_concept = beman::execution::receiver_tag;
        state *frame;
        constexpr auto set_value(this after self, int value) noexcept -> void;
    };

    /// Connects the term at @p Index.
    ///
    /// It is not inlined, for the reason `calling_frame::open_call` gives.
    template <int Index>
    [[gnu::noinline]] constexpr auto connect_term() noexcept -> void {
        term_.emplace(performed{value_}.connect(
            erased_receiver<int>::template to<after<Index>>(*this)));
    }

    /// Runs the term at @p Index and everything after it.
    template <int Index>
    static constexpr auto run_from(state *self) noexcept -> void;

    /// Runs the term at @p Index alone. Returns whether this frame is still
    /// there.
    template <int Index>
    static constexpr auto run_one(state *self) noexcept -> bool;

    /// The code of the first term. Asking for it instantiates every term at
    /// one depth, as in <smd/cps/linear_program.hpp>.
    [[nodiscard]] static consteval auto first_code();

    /// Runs steps for as long as one is pending.
    constexpr auto drive() noexcept -> void;

    int value_;
    bool driving_ = false;
    bool pending_ = false;
    step_code next_ = nullptr;
    Receiver receiver_;
    std::optional<performed::state<erased_receiver<int>>> term_;
};

} // namespace smd::cps

template <class Self, class... Env>
consteval auto smd::cps::performed::get_completion_signatures()
    -> detail::int_completion {
    return {};
}

template <class Receiver>
constexpr auto smd::cps::performed::connect(Receiver receiver) const
    -> state<Receiver> {
    return {operand, std::move(receiver)};
}

template <class Receiver>
constexpr auto smd::cps::performed::state<Receiver>::start() & noexcept
    -> void {
    if constexpr (std::is_trivially_copyable_v<Receiver>) {
        [[gnu::musttail]] return receiver.set_value(operand);
    } else {
        detail::deliver_value(std::move(receiver), operand);
    }
}

template <int Terms, smd::cps::chain Chain>
template <class Self, class... Env>
consteval auto smd::cps::erased_chain<Terms, Chain>::get_completion_signatures()
    -> detail::int_completion {
    return {};
}

template <int Terms, smd::cps::chain Chain>
template <class Receiver>
constexpr auto
smd::cps::erased_chain<Terms, Chain>::connect(Receiver receiver) const
    -> state<Receiver> {
    return {operand, std::move(receiver)};
}

template <int Terms, smd::cps::chain Chain>
template <class Receiver>
constexpr smd::cps::erased_chain<Terms, Chain>::state<Receiver>::state(
    int operand, Receiver receiver)
    : value_{operand}, receiver_{std::move(receiver)} {}

template <int Terms, smd::cps::chain Chain>
template <class Receiver>
template <int Index>
constexpr auto
smd::cps::erased_chain<Terms, Chain>::state<Receiver>::after<Index>::set_value(
    this after self, int value) noexcept -> void {
    self.frame->value_ = value;
    if constexpr (Chain == chain::loop) {
        self.frame->next_ = &run_one<Index + 1>;
        self.frame->pending_ = true;
        if (!self.frame->driving_) {
            self.frame->drive();
        }
    } else if constexpr (Chain == chain::tail_call) {
        [[gnu::musttail]] return run_from<Index + 1>(self.frame);
    } else {
        run_from<Index + 1>(self.frame);
    }
}

template <int Terms, smd::cps::chain Chain>
template <class Receiver>
template <int Index>
constexpr auto smd::cps::erased_chain<Terms, Chain>::state<Receiver>::run_from(
    state *self) noexcept -> void {
    if constexpr (Index == Terms) {
        detail::deliver_value(std::move(self->receiver_), self->value_);
    } else {
        self->template connect_term<Index>();
        if constexpr (Chain == chain::tail_call) {
            [[gnu::musttail]] return self->term_->start();
        } else {
            self->term_->start();
        }
    }
}

template <int Terms, smd::cps::chain Chain>
template <class Receiver>
template <int Index>
constexpr auto smd::cps::erased_chain<Terms, Chain>::state<Receiver>::run_one(
    state *self) noexcept -> bool {
    if constexpr (Index == Terms) {
        detail::deliver_value(std::move(self->receiver_), self->value_);
        return false;
    } else {
        self->template connect_term<Index>();
        self->term_->start();
        return true;
    }
}

template <int Terms, smd::cps::chain Chain>
template <class Receiver>
consteval auto
smd::cps::erased_chain<Terms, Chain>::state<Receiver>::first_code() {
    return []<int... Index>(std::integer_sequence<int, Index...>) {
        if constexpr (Chain == chain::loop) {
            return std::array{&run_one<Index>...}[0];
        } else {
            return std::array{&run_from<Index>...}[0];
        }
    }(std::make_integer_sequence<int, Terms + 1>{});
}

template <int Terms, smd::cps::chain Chain>
template <class Receiver>
constexpr auto
smd::cps::erased_chain<Terms, Chain>::state<Receiver>::drive() noexcept
    -> void {
    // A loop and not a scheme, for the reason `linear_state::drive` gives.
    // The flag is not redundant: with `-fsanitize=undefined` GCC does not
    // accept a null test of a function's address in a constant expression.
    driving_ = true;
    while (std::exchange(pending_, false)) {
        if (!next_(this)) {
            return;
        }
    }
    driving_ = false;
}

template <int Terms, smd::cps::chain Chain>
template <class Receiver>
constexpr auto
smd::cps::erased_chain<Terms, Chain>::state<Receiver>::start() & noexcept
    -> void {
    constexpr auto first = first_code();
    if constexpr (Chain == chain::loop) {
        next_ = first;
        pending_ = true;
        drive();
    } else {
        first(this);
    }
}

#endif
