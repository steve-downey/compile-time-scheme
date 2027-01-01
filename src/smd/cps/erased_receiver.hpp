// src/smd/cps/erased_receiver.hpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_ERASED_RECEIVER_HPP
#define SRC_SMD_CPS_ERASED_RECEIVER_HPP

#include <smd/cps/instructions.hpp>

#include <beman/execution/execution.hpp>

#include <concepts>
#include <type_traits>
#include <utility>

/// A continuation as two pointers: where its frame is and which code to
/// enter.
///
/// It is a receiver for the completions a compiled program has and no
/// others: one value, and one error if the program can fail. Everything else
/// a general facade would carry is fixed by the program, above all the type
/// of the environment.
namespace smd::cps {

/// The error type of something that cannot fail.
struct no_error {
    no_error() = delete;
};

/// What every frame that can be returned to begins with.
///
/// The environment is here and not in the receiver, so that a receiver stays
/// two words whatever the environment is, and reading it takes one step from
/// any depth of calls.
template <class Env>
struct continuation_frame {
    [[no_unique_address]] Env env; ///< The program's environment.
};

/// A receiver that is one pointer to a @p Frame, and takes itself by value
/// when it completes. Being in a register, it can be entered by a tail call.
template <class Continuation, class Frame>
concept continuation_of = beman::execution::receiver<Continuation> &&
                          std::is_trivially_copyable_v<Continuation> &&
                          sizeof(Continuation) == sizeof(Frame *) &&
                          requires(Frame *frame) { Continuation{frame}; };

/// A receiver that refers to a continuation and owns nothing.
///
/// @tparam Value What it is completed with.
/// @tparam Error What it fails with, or @ref no_error.
/// @tparam Env   The environment of the program it belongs to.
template <class Value, class Error = no_error,
          class Env = beman::execution::env<>>
class erased_receiver {
  public:
    using receiver_concept = beman::execution::receiver_tag;

    /// The continuation @p Continuation over @p frame.
    ///
    /// @p Continuation is an ordinary receiver whose only member is a pointer
    /// to @p Frame. It is made again when it is entered, so it needs no
    /// storage, and one frame can have any number of them.
    template <class Continuation, class Frame>
        requires std::derived_from<Frame, continuation_frame<Env>> &&
                 continuation_of<Continuation, Frame>
    [[nodiscard]] static constexpr auto to(Frame &frame) noexcept
        -> erased_receiver;

    constexpr auto set_value(this erased_receiver self, Value value) noexcept
        -> void;
    constexpr auto set_error(this erased_receiver self, Error error) noexcept
        -> void
        requires(!std::same_as<Error, no_error>);
    [[nodiscard]] constexpr auto get_env() const noexcept -> Env const &;

  private:
    static constexpr bool can_fail = !std::same_as<Error, no_error>;

    using frame_type = continuation_frame<Env>;
    using value_code = auto (*)(frame_type *, Value) noexcept -> void;
    using error_code = auto (*)(frame_type *, Error) noexcept -> void;

    /// The entry points of a continuation that can be failed.
    struct entry_points {
        value_code value;
        error_code error;
    };

    /// One way in needs no table.
    using code_type =
        std::conditional_t<can_fail, entry_points const *, value_code>;

    template <class Continuation, class Frame>
    static constexpr auto enter_value(frame_type *frame, Value value) noexcept
        -> void;
    template <class Continuation, class Frame>
    static constexpr auto enter_error(frame_type *frame, Error error) noexcept
        -> void;
    template <class Continuation, class Frame>
    static constexpr entry_points entries_of{&enter_value<Continuation, Frame>,
                                             &enter_error<Continuation, Frame>};

    constexpr erased_receiver(frame_type *frame, code_type code) noexcept;

    frame_type *frame_;
    code_type code_;
};

namespace detail {

/// Completes @p receiver with @p value, by its member where there is access.
/// As @ref complete, for any type of value.
template <class Receiver, class Value>
constexpr auto deliver_value(Receiver &&receiver, Value value) noexcept -> void;

/// Completes @p receiver with @p error.
template <class Receiver, class Error>
constexpr auto deliver_error(Receiver &&receiver, Error error) noexcept -> void;

/// A program's environment can be made from the environment @p Outer.
template <class Env, class Outer>
concept environment_from =
    std::constructible_from<Env, Outer const &> ||
    (std::is_empty_v<Env> && std::default_initializable<Env>);

/// The program's environment inside the one @p receiver offers.
template <class Env, class Receiver>
    requires environment_from<
        Env, std::remove_cvref_t<beman::execution::env_of_t<Receiver>>>
[[nodiscard]] constexpr auto make_environment(Receiver const &receiver) noexcept
    -> Env;

} // namespace detail

/// A frame that holds a receiver of any type and does nothing but pass
/// completions to it.
///
/// This is how a receiver that is not a pointer to a frame is erased.
template <class Receiver, class Value, class Error = no_error,
          class Env = beman::execution::env<>>
class receiver_frame : public continuation_frame<Env> {
  public:
    constexpr explicit receiver_frame(Receiver receiver);
    receiver_frame(receiver_frame &&) = delete;

    /// The receiver, erased. It must not be used after this frame is gone.
    [[nodiscard]] constexpr auto erased() noexcept
        -> erased_receiver<Value, Error, Env>;

  private:
    struct passed_on;

    Receiver receiver_;
};

/// The continuation of a @ref receiver_frame.
template <class Receiver, class Value, class Error, class Env>
struct receiver_frame<Receiver, Value, Error, Env>::passed_on {
    using receiver_concept = beman::execution::receiver_tag;

    receiver_frame *frame;

    constexpr auto set_value(this passed_on self, Value value) noexcept -> void;
    constexpr auto set_error(this passed_on self, Error error) noexcept -> void
        requires(!std::same_as<Error, no_error>);
};

} // namespace smd::cps

template <class Value, class Error, class Env>
template <class Continuation, class Frame>
    requires std::derived_from<Frame, smd::cps::continuation_frame<Env>> &&
             smd::cps::continuation_of<Continuation, Frame>
constexpr auto
smd::cps::erased_receiver<Value, Error, Env>::to(Frame &frame) noexcept
    -> erased_receiver {
    if constexpr (can_fail) {
        return {&frame, &entries_of<Continuation, Frame>};
    } else {
        return {&frame, &enter_value<Continuation, Frame>};
    }
}

template <class Value, class Error, class Env>
constexpr smd::cps::erased_receiver<Value, Error, Env>::erased_receiver(
    frame_type *frame, code_type code) noexcept
    : frame_{frame}, code_{code} {}

template <class Value, class Error, class Env>
constexpr auto smd::cps::erased_receiver<Value, Error, Env>::set_value(
    this erased_receiver self, Value value) noexcept -> void {
    value_code code{};
    if constexpr (can_fail) {
        code = self.code_->value;
    } else {
        code = self.code_;
    }
    if constexpr (std::is_trivially_copyable_v<Value>) {
        // With sanitizers GCC warns here that the address of a local can
        // escape, depending on what it inlined. In the dump of a program that
        // it warns about, the local is the erased receiver itself, and only
        // the sanitizers' own checks are given its address.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-musttail-local-addr"
        [[gnu::musttail]] return code(self.frame_, value);
#pragma GCC diagnostic pop
    } else {
        code(self.frame_, std::move(value));
    }
}

template <class Value, class Error, class Env>
constexpr auto smd::cps::erased_receiver<Value, Error, Env>::set_error(
    this erased_receiver self, Error error) noexcept -> void
    requires(!std::same_as<Error, no_error>)
{
    self.code_->error(self.frame_, std::move(error));
}

template <class Value, class Error, class Env>
constexpr auto
smd::cps::erased_receiver<Value, Error, Env>::get_env() const noexcept
    -> Env const & {
    return frame_->env;
}

template <class Value, class Error, class Env>
template <class Continuation, class Frame>
constexpr auto smd::cps::erased_receiver<Value, Error, Env>::enter_value(
    frame_type *frame, Value value) noexcept -> void {
    if constexpr (std::is_trivially_copyable_v<Value>) {
        [[gnu::musttail]] return Continuation{static_cast<Frame *>(frame)}
            .set_value(value);
    } else {
        Continuation{static_cast<Frame *>(frame)}.set_value(std::move(value));
    }
}

template <class Value, class Error, class Env>
template <class Continuation, class Frame>
constexpr auto smd::cps::erased_receiver<Value, Error, Env>::enter_error(
    frame_type *frame, Error error) noexcept -> void {
    Continuation{static_cast<Frame *>(frame)}.set_error(std::move(error));
}

template <class Receiver, class Value>
constexpr auto smd::cps::detail::deliver_value(Receiver &&receiver,
                                               Value value) noexcept -> void {
    if constexpr (requires {
                      std::forward<Receiver>(receiver).set_value(
                          std::move(value));
                  }) {
        std::forward<Receiver>(receiver).set_value(std::move(value));
    } else {
        beman::execution::set_value(std::forward<Receiver>(receiver),
                                    std::move(value));
    }
}

template <class Receiver, class Error>
constexpr auto smd::cps::detail::deliver_error(Receiver &&receiver,
                                               Error error) noexcept -> void {
    if constexpr (requires {
                      std::forward<Receiver>(receiver).set_error(
                          std::move(error));
                  }) {
        std::forward<Receiver>(receiver).set_error(std::move(error));
    } else {
        beman::execution::set_error(std::forward<Receiver>(receiver),
                                    std::move(error));
    }
}

template <class Env, class Receiver>
    requires smd::cps::detail::environment_from<
        Env, std::remove_cvref_t<beman::execution::env_of_t<Receiver>>>
constexpr auto
smd::cps::detail::make_environment(Receiver const &receiver) noexcept -> Env {
    // An empty environment is not asked for, because Beman's `get_env` is not
    // constexpr, and a receiver may have no member of that name.
    if constexpr (std::is_empty_v<Env> && std::default_initializable<Env>) {
        return Env{};
    } else {
        return Env(environment_of(receiver));
    }
}

template <class Receiver, class Value, class Error, class Env>
constexpr smd::cps::receiver_frame<Receiver, Value, Error, Env>::receiver_frame(
    Receiver receiver)
    : continuation_frame<Env>{detail::make_environment<Env>(receiver)},
      receiver_{std::move(receiver)} {}

template <class Receiver, class Value, class Error, class Env>
constexpr auto
smd::cps::receiver_frame<Receiver, Value, Error, Env>::erased() noexcept
    -> erased_receiver<Value, Error, Env> {
    return erased_receiver<Value, Error, Env>::template to<passed_on>(*this);
}

template <class Receiver, class Value, class Error, class Env>
constexpr auto
smd::cps::receiver_frame<Receiver, Value, Error, Env>::passed_on::set_value(
    this passed_on self, Value value) noexcept -> void {
    detail::deliver_value(std::move(self.frame->receiver_), std::move(value));
}

template <class Receiver, class Value, class Error, class Env>
constexpr auto
smd::cps::receiver_frame<Receiver, Value, Error, Env>::passed_on::set_error(
    this passed_on self, Error error) noexcept -> void
    requires(!std::same_as<Error, no_error>)
{
    detail::deliver_error(std::move(self.frame->receiver_), std::move(error));
}

#endif
