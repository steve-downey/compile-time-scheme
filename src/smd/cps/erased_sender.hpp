// src/smd/cps/erased_sender.hpp                                      -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_ERASED_SENDER_HPP
#define SRC_SMD_CPS_ERASED_SENDER_HPP

#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/frame_arena.hpp>
#include <smd/cps/instructions.hpp>

#include <beman/execution/execution.hpp>

#include <concepts>
#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

/// What a caller holds for a function body it cannot name, and the frame
/// the body runs in.
///
/// `task` is the general form of this. Here the completions, the environment
/// and the single use are fixed by the program, so there is no table to look
/// through, no query to forward and no coroutine, and the same code runs in a
/// constant expression.
namespace smd::cps {

/// The start of every callee's frame: how to run it and how to end it.
///
/// They are two code pointers in the frame, as in a coroutine's frame, and
/// not a table or virtual functions, which would put type names in the
/// executable.
struct activation {
    using code_type = auto (*)(activation *) noexcept -> void;

    code_type start; ///< Starts the callee.
    code_type close; ///< Destroys the frame and gives its storage back.
};

/// The operation state of an @ref erased_sender whose caller has a frame of
/// its own: one pointer, which owns the callee's frame.
class erased_operation {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    /// Refers to no callee.
    constexpr erased_operation() = default;
    constexpr explicit erased_operation(activation *callee) noexcept;

    constexpr auto start() & noexcept -> void;

    /// Ends the callee's frame now. The callee must have completed, or not
    /// have been started.
    constexpr auto close() noexcept -> void;

  private:
    struct closer {
        constexpr auto operator()(activation *callee) const noexcept -> void;
    };
    std::unique_ptr<activation, closer> callee_;
};

/// The operation state for a receiver of any other type, which holds that
/// receiver.
template <class Receiver, class Value, class Error, class Env>
class boundary_operation;

namespace detail {

/// How a sender behind the facade may complete.
template <class Value, class Error>
struct closed_completions {
    using type = beman::execution::completion_signatures<
        beman::execution::set_value_t(Value),
        beman::execution::set_error_t(Error)>;
};
template <class Value>
struct closed_completions<Value, no_error> {
    using type =
        beman::execution::completion_signatures<beman::execution::set_value_t(
            Value)>;
};

/// Whether every one of @p Signatures is among those above.
template <class Signatures, class Value, class Error>
inline constexpr bool stays_within = false;
template <class... Signatures, class Value, class Error>
inline constexpr bool stays_within<
    beman::execution::completion_signatures<Signatures...>, Value, Error> =
    ((std::same_as<Signatures, beman::execution::set_value_t(Value)> ||
      (!std::same_as<Error, no_error> &&
       std::same_as<Signatures, beman::execution::set_error_t(Error)>)) &&
     ...);

/// Connects by the member where that gives what the customisation point
/// gives, because the member can be `constexpr`.
template <class Sender, class Receiver>
[[nodiscard]] constexpr auto connect_directly(Sender &&sender,
                                              Receiver receiver)
    -> beman::execution::connect_result_t<Sender, Receiver>;

/// A callee's frame: the operation state of its sender, connected to an
/// erased receiver.
///
/// Its type names the callee and the erased types, and never the caller.
template <class Sender, class Receiver>
struct activation_frame;

} // namespace detail

/// A sender that can stand behind an @ref erased_sender: it completes with
/// one @p Value, or with an @p Error if there is such a thing, and in no
/// other way.
template <class Sender, class Value, class Error, class Env>
concept erasable_sender =
    beman::execution::sender<Sender> &&
    std::same_as<Sender, std::remove_cvref_t<Sender>> &&
    detail::stays_within<
        beman::execution::completion_signatures_of_t<Sender, Env>, Value,
        Error>;

/// A sender that refers to another and does not say which.
///
/// It owns nothing, so making and copying one costs nothing. The sender
/// it refers to holds the call's arguments, and is moved into the callee's
/// frame by `connect`; it must live until then and need not live longer, except
/// that in a constant expression an operation with a receiver from outside
/// needs it until `start`. It can be connected once.
///
/// The callee's frame is one piece of storage for each call, taken when
/// `connect` runs: from the arena the environment offers, or from `new` if it
/// offers none, the arena is full, or this is a constant expression.
template <class Value, class Error = no_error,
          class Env = beman::execution::env<>>
class erased_sender {
  public:
    using sender_concept = beman::execution::sender_tag;

    /// Refers to @p sender.
    template <erasable_sender<Value, Error, Env> Sender>
        requires(!std::same_as<Sender, erased_sender>)
    constexpr explicit erased_sender(Sender &sender) noexcept;

    /// How this sender completes: the same for every one of these.
    template <class Self, class... Outer>
        requires(sizeof...(Outer) == 0
                     ? std::is_empty_v<Env>
                     : (detail::environment_from<Env, Outer> && ...))
    [[nodiscard]] static consteval auto get_completion_signatures() ->
        typename detail::closed_completions<Value, Error>::type;

    /// Makes the callee's frame, which will return to @p receiver.
    [[nodiscard]] constexpr auto
    connect(erased_receiver<Value, Error, Env> receiver) const
        -> erased_operation;

    /// Binds this sender to a receiver from outside the program.
    template <class Receiver>
        requires(!std::same_as<Receiver, erased_receiver<Value, Error, Env>>)
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> boundary_operation<Receiver, Value, Error, Env>;

  private:
    using open_code = auto (*)(void *, erased_receiver<Value, Error, Env>)
        -> activation *;

    template <class Sender>
    static constexpr auto open(void *sender,
                               erased_receiver<Value, Error, Env> receiver)
        -> activation *;

    void *sender_;
    open_code open_;
};

/// The frame of something that calls: it can be returned to, and holds the
/// call in progress, one at a time.
template <class Value, class Error = no_error,
          class Env = beman::execution::env<>>
class calling_frame : public continuation_frame<Env> {
  protected:
    constexpr explicit calling_frame(Env env) noexcept;

    /// Makes a frame for @p callee, through the facade, that returns to
    /// @p Continuation. The frame of the call before must have been closed.
    ///
    /// It is never inlined, so that @p callee is gone before the call starts.
    /// Otherwise its address would be that of a local of a function that
    /// leaves by a tail call. The definition is here because GCC warns of a
    /// second declaration of a `constexpr` function that is not inlined.
    template <class Continuation, class Self, class Sender>
    [[gnu::noinline]] constexpr auto open_call(this Self &self, Sender callee)
        -> void {
        using erased = erased_sender<Value, Error, Env>;
        auto const receiver =
            erased_receiver<Value, Error, Env>::template to<Continuation>(self);
        if constexpr (std::same_as<Sender, erased>) {
            self.callee_ = callee.connect(receiver);
        } else {
            self.callee_ = erased{callee}.connect(receiver);
        }
    }

    /// Runs the call. This frame may be gone when it returns.
    constexpr auto start_call() noexcept -> void;

    /// Ends the callee's frame. A continuation does this first, so that
    /// frames end in the opposite order to their beginning.
    constexpr auto close_call() noexcept -> void;

  private:
    erased_operation callee_;
};

template <class Receiver, class Value, class Error, class Env>
class boundary_operation {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    constexpr boundary_operation(erased_sender<Value, Error, Env> sender,
                                 Receiver receiver);
    boundary_operation(boundary_operation &&) = delete;

    constexpr auto start() & noexcept -> void;

  private:
    receiver_frame<Receiver, Value, Error, Env> outer_;
    erased_sender<Value, Error, Env> sender_;
    erased_operation callee_;
};

template <class Sender, class Receiver>
struct detail::activation_frame : activation {
    using environment =
        std::remove_cvref_t<beman::execution::env_of_t<Receiver>>;
    using operation_type = beman::execution::connect_result_t<Sender, Receiver>;

    struct nowhere {};
    /// The arena this frame is in, if frames go in arenas; null if this one
    /// did not.
    using arena_pointer = std::conditional_t<supplies_frame_arena<environment>,
                                             frame_arena *, nowhere>;

    [[no_unique_address]] arena_pointer arena;
    operation_type operation;

    constexpr activation_frame(arena_pointer place, Sender &&sender,
                               Receiver receiver);

    /// Makes a frame where the environment of @p receiver says.
    [[nodiscard]] static constexpr auto make(Sender &&sender, Receiver receiver)
        -> activation *;

    static constexpr auto start_code(activation *self) noexcept -> void;
    static constexpr auto close_code(activation *self) noexcept -> void;
};

} // namespace smd::cps

constexpr smd::cps::erased_operation::erased_operation(
    activation *callee) noexcept
    : callee_{callee} {}

constexpr auto smd::cps::erased_operation::start() & noexcept -> void {
    activation *const callee = callee_.get();
    [[gnu::musttail]] return callee->start(callee);
}

constexpr auto smd::cps::erased_operation::close() noexcept -> void {
    callee_.reset();
}

constexpr auto smd::cps::erased_operation::closer::operator()(
    activation *callee) const noexcept -> void {
    callee->close(callee);
}

template <class Sender, class Receiver>
constexpr auto smd::cps::detail::connect_directly(Sender &&sender,
                                                  Receiver receiver)
    -> beman::execution::connect_result_t<Sender, Receiver> {
    if constexpr (requires {
                      {
                          std::forward<Sender>(sender).connect(receiver)
                      } -> std::same_as<
                          beman::execution::connect_result_t<Sender, Receiver>>;
                  }) {
        return std::forward<Sender>(sender).connect(receiver);
    } else {
        return beman::execution::connect(std::forward<Sender>(sender),
                                         std::move(receiver));
    }
}

template <class Sender, class Receiver>
constexpr smd::cps::detail::activation_frame<
    Sender, Receiver>::activation_frame(arena_pointer place, Sender &&sender,
                                        Receiver receiver)
    : activation{&start_code, &close_code}, arena{place},
      operation(connect_directly(std::move(sender), receiver)) {}

template <class Sender, class Receiver>
constexpr auto smd::cps::detail::activation_frame<Sender, Receiver>::make(
    Sender &&sender, Receiver receiver) -> activation * {
    if constexpr (supplies_frame_arena<environment>) {
        if !consteval {
            frame_arena &arena = get_frame_arena(receiver.get_env());
            if (void *const place = arena.allocate(sizeof(activation_frame),
                                                   alignof(activation_frame))) {
                return ::new (place)
                    activation_frame(&arena, std::move(sender), receiver);
            }
        }
    }
    return new activation_frame({}, std::move(sender), receiver);
}

template <class Sender, class Receiver>
constexpr auto smd::cps::detail::activation_frame<Sender, Receiver>::start_code(
    activation *self) noexcept -> void {
    operation_type &operation =
        static_cast<activation_frame *>(self)->operation;
    if constexpr (requires { operation.start(); }) {
        [[gnu::musttail]] return operation.start();
    } else {
        // The members of Beman's own operation states are private.
        beman::execution::start(operation);
    }
}

template <class Sender, class Receiver>
constexpr auto smd::cps::detail::activation_frame<Sender, Receiver>::close_code(
    activation *self) noexcept -> void {
    auto *const frame = static_cast<activation_frame *>(self);
    if constexpr (supplies_frame_arena<environment>) {
        if (frame_arena *const arena = frame->arena) {
            std::destroy_at(frame);
            arena->release(frame, sizeof(activation_frame));
            return;
        }
    }
    delete frame;
}

template <class Value, class Error, class Env>
template <smd::cps::erasable_sender<Value, Error, Env> Sender>
    requires(!std::same_as<Sender, smd::cps::erased_sender<Value, Error, Env>>)
constexpr smd::cps::erased_sender<Value, Error, Env>::erased_sender(
    Sender &sender) noexcept
    : sender_{&sender}, open_{&open<Sender>} {}

template <class Value, class Error, class Env>
template <class Self, class... Outer>
    requires(sizeof...(Outer) == 0
                 ? std::is_empty_v<Env>
                 : (smd::cps::detail::environment_from<Env, Outer> && ...))
consteval auto
smd::cps::erased_sender<Value, Error, Env>::get_completion_signatures() ->
    typename detail::closed_completions<Value, Error>::type {
    return {};
}

template <class Value, class Error, class Env>
constexpr auto smd::cps::erased_sender<Value, Error, Env>::connect(
    erased_receiver<Value, Error, Env> receiver) const -> erased_operation {
    return erased_operation{open_(sender_, receiver)};
}

template <class Value, class Error, class Env>
template <class Receiver>
    requires(
        !std::same_as<Receiver, smd::cps::erased_receiver<Value, Error, Env>>)
constexpr auto
smd::cps::erased_sender<Value, Error, Env>::connect(Receiver receiver) const
    -> boundary_operation<Receiver, Value, Error, Env> {
    return {*this, std::move(receiver)};
}

template <class Value, class Error, class Env>
template <class Sender>
constexpr auto smd::cps::erased_sender<Value, Error, Env>::open(
    void *sender, erased_receiver<Value, Error, Env> receiver) -> activation * {
    return detail::
        activation_frame<Sender, erased_receiver<Value, Error, Env>>::make(
            std::move(*static_cast<Sender *>(sender)), receiver);
}

template <class Value, class Error, class Env>
constexpr smd::cps::calling_frame<Value, Error, Env>::calling_frame(
    Env env) noexcept
    : continuation_frame<Env>{std::move(env)} {}

template <class Value, class Error, class Env>
constexpr auto smd::cps::calling_frame<Value, Error, Env>::start_call() noexcept
    -> void {
    [[gnu::musttail]] return callee_.start();
}

template <class Value, class Error, class Env>
constexpr auto smd::cps::calling_frame<Value, Error, Env>::close_call() noexcept
    -> void {
    callee_.close();
}

template <class Receiver, class Value, class Error, class Env>
constexpr smd::cps::boundary_operation<Receiver, Value, Error, Env>::
    boundary_operation(erased_sender<Value, Error, Env> sender,
                       Receiver receiver)
    : outer_{std::move(receiver)}, sender_{sender} {
    // GCC cannot follow the address of an object that is being returned once
    // it is stored outside that object, as it would be here in the callee's
    // frame. So a constant expression makes the callee's frame in `start`.
    if !consteval {
        callee_ = sender_.connect(outer_.erased());
    }
}

template <class Receiver, class Value, class Error, class Env>
constexpr auto
smd::cps::boundary_operation<Receiver, Value, Error, Env>::start() & noexcept
    -> void {
    if consteval {
        callee_ = sender_.connect(outer_.erased());
    }
    callee_.start();
}

#endif
