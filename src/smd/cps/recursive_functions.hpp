// src/smd/cps/recursive_functions.hpp                                -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_RECURSIVE_FUNCTIONS_HPP
#define SRC_SMD_CPS_RECURSIVE_FUNCTIONS_HPP

#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/erased_sender.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/linear_program.hpp>

#include <beman/execution/execution.hpp>

#include <concepts>
#include <utility>

/// Function bodies written by hand as a compiler would write them: senders
/// with a frame of their own that call one another through
/// <smd/cps/erased_sender.hpp>.
///
/// Nothing here returns until the whole program has completed: a callee
/// completes by calling into its caller. So with @ref chain::call the C++
/// stack grows with every call a program makes, and not only with the depth
/// of its recursion.
namespace smd::cps {

namespace detail {

/// Returns @p value to @p receiver, by a tail call if @p Chain asks for one
/// and the receiver is one that can be entered so.
template <chain Chain, class Env, class Receiver>
constexpr auto return_to(Receiver &receiver, int value) noexcept -> void;

} // namespace detail

/// `triangle(n) = n = 0 ? 0 : n + triangle(n - 1)`, which is not a tail call.
///
/// @tparam Env   The program's environment, which says where frames go.
/// @tparam Chain Whether a body leaves by a plain call or by a tail call.
template <class Env = beman::execution::env<>, chain Chain = chain::tail_call>
struct triangle {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    class state;

    int n; ///< The argument.

    template <class Self, class... Outer>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> detail::int_completion;

    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> state<Receiver>;
};

/// The frame of a @ref triangle.
template <class Env, chain Chain>
template <class Receiver>
class triangle<Env, Chain>::state : public calling_frame<int, no_error, Env> {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    constexpr state(int n, Receiver receiver);
    state(state &&) = delete;

    constexpr auto start() & noexcept -> void;

  private:
    /// Where the recursive call returns to.
    struct returned {
        using receiver_concept = beman::execution::receiver_tag;
        state *frame;
        constexpr auto set_value(this returned self, int value) noexcept
            -> void;
    };

    int n_;
    Receiver receiver_;
};

/// Which of Hofstadter's two sequences.
enum class hofstadter_sequence : unsigned char { female, male };

/// Hofstadter's female and male sequences, which call each other:
/// `F(0) = 1`, `F(n) = n - M(F(n - 1))`, `M(0) = 0`, `M(n) = n - F(M(n - 1))`.
///
/// Each body makes two calls, so its frame has two continuations.
template <hofstadter_sequence Which, class Env = beman::execution::env<>,
          chain Chain = chain::tail_call>
struct hofstadter {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    class state;

    int n; ///< The argument.

    template <class Self, class... Outer>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> detail::int_completion;

    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> state<Receiver>;
};

/// The frame of a @ref hofstadter.
template <hofstadter_sequence Which, class Env, chain Chain>
template <class Receiver>
class hofstadter<Which, Env, Chain>::state
    : public calling_frame<int, no_error, Env> {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    constexpr state(int n, Receiver receiver);
    state(state &&) = delete;

    constexpr auto start() & noexcept -> void;

  private:
    static constexpr bool is_female = Which == hofstadter_sequence::female;
    using other = hofstadter<is_female ? hofstadter_sequence::male
                                       : hofstadter_sequence::female,
                             Env, Chain>;

    /// Where the call of this sequence returns to: call the other one.
    struct inner_returned {
        using receiver_concept = beman::execution::receiver_tag;
        state *frame;
        constexpr auto set_value(this inner_returned self, int value) noexcept
            -> void;
    };

    /// Where the call of the other sequence returns to.
    struct outer_returned {
        using receiver_concept = beman::execution::receiver_tag;
        state *frame;
        constexpr auto set_value(this outer_returned self, int value) noexcept
            -> void;
    };

    int n_;
    Receiver receiver_;
};

} // namespace smd::cps

template <smd::cps::chain Chain, class Env, class Receiver>
constexpr auto smd::cps::detail::return_to(Receiver &receiver,
                                           int value) noexcept -> void {
    if constexpr (Chain == chain::tail_call &&
                  std::same_as<Receiver, erased_receiver<int, no_error, Env>>) {
        [[gnu::musttail]] return receiver.set_value(value);
    } else {
        deliver_value(std::move(receiver), value);
    }
}

template <class Env, smd::cps::chain Chain>
template <class Self, class... Outer>
consteval auto smd::cps::triangle<Env, Chain>::get_completion_signatures()
    -> detail::int_completion {
    return {};
}

template <class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr auto smd::cps::triangle<Env, Chain>::connect(Receiver receiver) const
    -> state<Receiver> {
    return {n, std::move(receiver)};
}

template <class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr smd::cps::triangle<Env, Chain>::state<Receiver>::state(
    int n, Receiver receiver)
    : calling_frame<int, no_error, Env>{detail::make_environment<Env>(
          receiver)},
      n_{n}, receiver_{std::move(receiver)} {}

template <class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr auto
smd::cps::triangle<Env, Chain>::state<Receiver>::start() & noexcept -> void {
    if (n_ == 0) {
        if constexpr (Chain == chain::tail_call) {
            [[gnu::musttail]] return detail::return_to<Chain, Env>(receiver_,
                                                                   0);
        } else {
            return detail::return_to<Chain, Env>(receiver_, 0);
        }
    }
    this->template open_call<returned>(triangle{n_ - 1});
    if constexpr (Chain == chain::tail_call) {
        [[gnu::musttail]] return this->start_call();
    } else {
        this->start_call();
    }
}

template <class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr auto
smd::cps::triangle<Env, Chain>::state<Receiver>::returned::set_value(
    this returned self, int value) noexcept -> void {
    self.frame->close_call();
    if constexpr (Chain == chain::tail_call) {
        [[gnu::musttail]] return detail::return_to<Chain, Env>(
            self.frame->receiver_, self.frame->n_ + value);
    } else {
        detail::return_to<Chain, Env>(self.frame->receiver_,
                                      self.frame->n_ + value);
    }
}

template <smd::cps::hofstadter_sequence Which, class Env, smd::cps::chain Chain>
template <class Self, class... Outer>
consteval auto
smd::cps::hofstadter<Which, Env, Chain>::get_completion_signatures()
    -> detail::int_completion {
    return {};
}

template <smd::cps::hofstadter_sequence Which, class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr auto
smd::cps::hofstadter<Which, Env, Chain>::connect(Receiver receiver) const
    -> state<Receiver> {
    return {n, std::move(receiver)};
}

template <smd::cps::hofstadter_sequence Which, class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr smd::cps::hofstadter<Which, Env, Chain>::state<Receiver>::state(
    int n, Receiver receiver)
    : calling_frame<int, no_error, Env>{detail::make_environment<Env>(
          receiver)},
      n_{n}, receiver_{std::move(receiver)} {}

template <smd::cps::hofstadter_sequence Which, class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr auto
smd::cps::hofstadter<Which, Env, Chain>::state<Receiver>::start() & noexcept
    -> void {
    if (n_ == 0) {
        if constexpr (Chain == chain::tail_call) {
            [[gnu::musttail]] return detail::return_to<Chain, Env>(
                receiver_, is_female ? 1 : 0);
        } else {
            return detail::return_to<Chain, Env>(receiver_, is_female ? 1 : 0);
        }
    }
    this->template open_call<inner_returned>(hofstadter{n_ - 1});
    if constexpr (Chain == chain::tail_call) {
        [[gnu::musttail]] return this->start_call();
    } else {
        this->start_call();
    }
}

template <smd::cps::hofstadter_sequence Which, class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr auto smd::cps::hofstadter<Which, Env, Chain>::state<
    Receiver>::inner_returned::set_value(this inner_returned self,
                                         int value) noexcept -> void {
    self.frame->close_call();
    self.frame->template open_call<outer_returned>(other{value});
    if constexpr (Chain == chain::tail_call) {
        [[gnu::musttail]] return self.frame->start_call();
    } else {
        self.frame->start_call();
    }
}

template <smd::cps::hofstadter_sequence Which, class Env, smd::cps::chain Chain>
template <class Receiver>
constexpr auto smd::cps::hofstadter<Which, Env, Chain>::state<
    Receiver>::outer_returned::set_value(this outer_returned self,
                                         int value) noexcept -> void {
    self.frame->close_call();
    if constexpr (Chain == chain::tail_call) {
        [[gnu::musttail]] return detail::return_to<Chain, Env>(
            self.frame->receiver_, self.frame->n_ - value);
    } else {
        detail::return_to<Chain, Env>(self.frame->receiver_,
                                      self.frame->n_ - value);
    }
}

#endif
