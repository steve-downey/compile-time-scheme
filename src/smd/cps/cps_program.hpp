// src/smd/cps/cps_program.hpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CPS_PROGRAM_HPP
#define SRC_SMD_CPS_CPS_PROGRAM_HPP

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cps/chain.hpp>
#include <smd/cps/check_cps.hpp>
#include <smd/cps/core_check.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_program.hpp>
#include <smd/cps/core_runtime.hpp>
#include <smd/cps/core_source.hpp>
#include <smd/cps/cps_code.hpp>
#include <smd/cps/cps_form.hpp>
#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/program_tag.hpp>

#include <beman/execution/execution.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <meta>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

/// The encoding of a program in continuation-passing form as senders and
/// receivers.
///
/// A continuation of the form is a receiver, @ref cps_continuation, named by
/// the program and its label. Calling it is completing that receiver, and its
/// parameter is the value it is completed with. It keeps the value in the
/// frame, where the continuations in its scope can read it.
namespace smd::cps {

/// How the continuations of a program are entered.
enum class entering : unsigned char {
    /// The caller names the continuation, and a serious term is performed by
    /// the block that ends in it.
    indexed,
    /// Each continuation is entered through an erased receiver, and each
    /// serious term is a sender that is connected to one.
    erased
};

/// Why the program @p Tag stands for cannot be compiled, as one line of text
/// in static storage. It is empty if the program can be compiled.
template <program_tag Tag>
[[nodiscard]] consteval auto diagnose_cps_program() -> std::string_view;

/// The operation state of a whole @ref cps_program.
template <class Program, class Receiver>
class cps_frame;

/// The program that @p Tag stands for, as a sender, by way of its
/// continuation-passing form.
///
/// It completes as @ref core_program does, and needs the same environment.
/// Instructions are never chained by ordinary calls.
///
/// @tparam Entering How its continuations are entered.
/// @tparam Chain    How one block hands over to the next.
/// @tparam Cut      Which terms are serious.
template <program_tag Tag, entering Entering = entering::indexed,
          chain Chain = chain::loop, cut Cut = cut::suspensions>
    requires(Chain != chain::call)
struct cps_program {
    static_assert(diagnose_cps_program<Tag>().empty(),
                  diagnose_cps_program<Tag>());

    using sender_concept = beman::execution::sender_tag;
    using tag = Tag; ///< What the program does.

    /// How its continuations are entered.
    static constexpr entering entry = Entering;
    /// How its blocks are chained.
    static constexpr chain chaining = Chain;
    /// Which terms are serious.
    static constexpr cut cutting = Cut;

    /// How this sender completes. It is a dependent sender, because where its
    /// heap is depends on the environment.
    template <class Self, supplies_heap Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> core_completions;

    /// Binds this program to its continuation.
    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> cps_frame<cps_program, Receiver>;
};

/// A serious term as a sender: a builtin whose arguments are in a frame.
///
/// It leaves the result where its first argument was, and completes with the
/// address of it. Completing with the value itself would mean copying an
/// `eval::value` out of a parameter on the way to a tail call, and GCC takes
/// that for an address that escapes.
struct builtin_call {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    struct state;

    cl::eval::builtin_op op{};          ///< What to apply.
    cl::eval::value *place{};           ///< The first argument.
    int count{};                        ///< How many.
    cl::eval::standard_symbols known{}; ///< `NIL` and `T`.

    /// How this sender completes, wherever there is a heap.
    template <class Self, supplies_heap Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> beman::execution::completion_signatures<
            beman::execution::set_value_t(cl::eval::value const *),
            beman::execution::set_error_t(cl::foundation::parse_error)>;

    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> state<Receiver>;
};

/// The operation state of a @ref builtin_call.
template <class Receiver>
struct builtin_call::state {
    using operation_state_concept = beman::execution::operation_state_tag;

    builtin_call call;
    Receiver receiver;

    constexpr auto start() & noexcept -> void;

  private:
    /// Applies the builtin, and completes the receiver if it signals.
    ///
    /// It is not inlined, for the reason `cps_frame::run_apart` gives.
    /// @return Whether it did not signal.
    [[gnu::noinline]] constexpr auto apply() noexcept -> bool {
        if (diagnostic const message = apply_in_place(
                call.op, call.place, call.count,
                get_heap(detail::environment_of(receiver)), call.known)) {
            receiver.set_error(cl::foundation::parse_error{{}, *message});
            return false;
        }
        return true;
    }
};

/// The continuation @p Label of a program, as a receiver. The label
/// @ref cps_return stands for the receiver of the program itself.
template <class Program, class Receiver, int Label>
struct cps_continuation_receiver {
    using receiver_concept = beman::execution::receiver_tag;

    cps_frame<Program, Receiver> *frame; ///< The running program.

    /// Calls the continuation with the value @p result refers to. The value
    /// is in the frame, so nothing refers to a local when this is a tail
    /// call.
    constexpr auto set_value(this cps_continuation_receiver self,
                             cl::eval::value const *result) noexcept -> void;
    constexpr auto set_error(this cps_continuation_receiver self,
                             cl::foundation::parse_error error) noexcept
        -> void;

    /// The environment of the program's own receiver.
    [[nodiscard]] constexpr auto get_env() const noexcept
        -> decltype(detail::environment_of(std::declval<Receiver const &>()));
};

namespace detail {

/// The type of the environment that @p Receiver offers.
template <class Receiver>
using environment_type = std::remove_cvref_t<decltype(environment_of(
    std::declval<Receiver const &>()))>;

/// What a frame needs so that erased receivers can refer to it.
template <class Program, class Receiver>
struct cps_frame_base {
    constexpr explicit cps_frame_base(Receiver const &) noexcept {}
};

template <class Program, class Receiver>
    requires(Program::entry == entering::erased)
struct cps_frame_base<Program, Receiver>
    : continuation_frame<environment_type<Receiver>> {
    /// The receiver that every serious term is connected to.
    using continuation =
        erased_receiver<cl::eval::value const *, cl::foundation::parse_error,
                        environment_type<Receiver>>;

    constexpr explicit cps_frame_base(Receiver const &receiver) noexcept;

    /// The serious term that is running.
    std::optional<builtin_call::state<continuation>> term{};

    /// Where a continuation that is entered from the loop leaves its label.
    /// It points out of the frame, because a block that completes the
    /// program may not touch the frame again.
    [[no_unique_address]] std::conditional_t<Program::chaining == chain::loop,
                                             int *, std::monostate> next{};
};

} // namespace detail

/// The frame of a running program: its receiver and its values.
template <class Program, class Receiver>
class cps_frame : public detail::cps_frame_base<Program, Receiver> {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    constexpr explicit cps_frame(Receiver receiver);
    cps_frame(cps_frame &&) = delete;

    constexpr auto start() & noexcept -> void;

  private:
    template <class, class, int>
    friend struct cps_continuation_receiver;

    using code_tag = from_form<typename Program::tag>;

    /// What a block returns when the program has completed.
    static constexpr int halt = cps_return;
    static constexpr bool is_erased = Program::entry == entering::erased;
    static constexpr bool is_looped = Program::chaining == chain::loop;

    /// The program's code.
    [[nodiscard]] static consteval auto code() -> auto const &;

    /// How many places the frame has.
    [[nodiscard]] static consteval auto width() -> std::size_t;

    /// Runs @p Count steps from the one at @p First.
    /// @return The diagnostic if one of them signaled.
    template <int First, int Count>
    [[nodiscard]] constexpr auto run_steps() noexcept -> diagnostic;

    /// Runs steps as @ref run_steps does, and completes the program if one of
    /// them signals.
    ///
    /// It is not inlined, so that none of its locals is in a function that
    /// leaves by a tail call. GCC cannot always see that the callee has no use
    /// for the address of one, and warns.
    /// @return Whether none of them signaled.
    template <int First, int Count>
    [[gnu::noinline]] constexpr auto run_apart() noexcept -> bool {
        if (diagnostic const message = run_steps<First, Count>()) {
            detail::complete_error(std::move(receiver_),
                                   cl::foundation::parse_error{{}, *message});
            return false;
        }
        return true;
    }

    /// Whether the value in @p Place is `nil`. It is not inlined, for the same
    /// reason.
    template <int Place>
    [[nodiscard, gnu::noinline]] constexpr auto finds_nil() const noexcept
        -> bool {
        static constexpr cl::eval::standard_symbols known = code().known;
        return cl::eval::is_false(places_[Place], known);
    }

    /// Connects the serious term that ends the block @p Label.
    ///
    /// It is not inlined, for the reason `calling_frame::open_call` gives.
    template <int Label>
    [[gnu::noinline]] constexpr auto connect_term() noexcept -> void {
        static constexpr cps_block now = code().blocks[Label];
        static constexpr cl::eval::standard_symbols known = code().known;
        this->term.emplace(
            builtin_call{now.op, places_.data() + now.place, now.operand_count,
                         known}
                .connect(cps_frame::continuation::template to<
                         cps_continuation_receiver<Program, Receiver,
                                                   now.target>>(*this)));
    }

    /// Calls the continuation @p Target with the value in @p Place, and runs
    /// it and everything after it.
    template <int Target, int Place>
    static constexpr auto call(cps_frame &self) noexcept -> void;

    /// Calls the continuation @p Target with the value in @p Place.
    /// @return The label of the block to run next, or @c halt.
    template <int Target, int Place>
    static constexpr auto hand_over(cps_frame &self) noexcept -> int;

    /// Runs the block @p Label and everything after it.
    template <int Label>
    static constexpr auto run_from(cps_frame &self) noexcept -> void;

    /// Runs the block @p Label alone.
    /// @return The label of the block to run next, or @c halt.
    template <int Label>
    static constexpr auto run_one(cps_frame &self) noexcept -> int;

    /// Every block, by label.
    [[nodiscard]] static consteval auto make_blocks();

    Receiver receiver_;
    std::array<cl::eval::value, width()> places_{};
};

} // namespace smd::cps

template <smd::cps::program_tag Tag>
consteval auto smd::cps::diagnose_cps_program() -> std::string_view {
    if (elaborated_of<Tag>.error) {
        // With the position, which the check of the core tree does not have.
        return diagnose_core_program<Tag>();
    }
    // Copied, for the reason given in `make_cps_form`.
    auto const program = elaborated_of<Tag>;
    auto const problem = check_core(program);
    return problem ? std::define_static_string(describe(*problem))
                   : std::string_view{};
}

template <smd::cps::program_tag Tag, smd::cps::entering Entering,
          smd::cps::chain Chain, smd::cps::cut Cut>
    requires(Chain != smd::cps::chain::call)
template <class Self, smd::cps::supplies_heap Env>
consteval auto
smd::cps::cps_program<Tag, Entering, Chain, Cut>::get_completion_signatures()
    -> core_completions {
    return {};
}

template <smd::cps::program_tag Tag, smd::cps::entering Entering,
          smd::cps::chain Chain, smd::cps::cut Cut>
    requires(Chain != smd::cps::chain::call)
template <class Receiver>
constexpr auto smd::cps::cps_program<Tag, Entering, Chain, Cut>::connect(
    Receiver receiver) const -> cps_frame<cps_program, Receiver> {
    return cps_frame<cps_program, Receiver>{std::move(receiver)};
}

template <class Self, smd::cps::supplies_heap Env>
consteval auto smd::cps::builtin_call::get_completion_signatures()
    -> beman::execution::completion_signatures<
        beman::execution::set_value_t(cl::eval::value const *),
        beman::execution::set_error_t(cl::foundation::parse_error)> {
    return {};
}

template <class Receiver>
constexpr auto smd::cps::builtin_call::connect(Receiver receiver) const
    -> state<Receiver> {
    return {*this, std::move(receiver)};
}

template <class Receiver>
constexpr auto smd::cps::builtin_call::state<Receiver>::start() & noexcept
    -> void {
    if (!apply()) {
        return;
    }
    if constexpr (std::is_trivially_copyable_v<Receiver>) {
        [[gnu::musttail]] return receiver.set_value(call.place);
    } else {
        std::move(receiver).set_value(call.place);
    }
}

template <class Program, class Receiver, int Label>
constexpr auto
smd::cps::cps_continuation_receiver<Program, Receiver, Label>::set_value(
    this cps_continuation_receiver self, cl::eval::value const *result) noexcept
    -> void {
    using frame_type = cps_frame<Program, Receiver>;
    if constexpr (Label == cps_return) {
        detail::complete_value(std::move(self.frame->receiver_), *result);
    } else {
        constexpr int place = frame_type::code().blocks[Label].parameter;
        if constexpr (place >= 0) {
            self.frame->places_[place] = *result;
        }
        if constexpr (frame_type::is_looped) {
            *self.frame->next = Label;
        } else {
            [[gnu::musttail]] return frame_type::template run_from<Label>(
                *self.frame);
        }
    }
}

template <class Program, class Receiver, int Label>
constexpr auto
smd::cps::cps_continuation_receiver<Program, Receiver, Label>::set_error(
    this cps_continuation_receiver self,
    cl::foundation::parse_error error) noexcept -> void {
    detail::complete_error(std::move(self.frame->receiver_), error);
}

template <class Program, class Receiver, int Label>
constexpr auto
smd::cps::cps_continuation_receiver<Program, Receiver, Label>::get_env()
    const noexcept
    -> decltype(detail::environment_of(std::declval<Receiver const &>())) {
    return detail::environment_of(frame->receiver_);
}

template <class Program, class Receiver>
    requires(Program::entry == smd::cps::entering::erased)
constexpr smd::cps::detail::cps_frame_base<Program, Receiver>::cps_frame_base(
    Receiver const &receiver) noexcept
    : continuation_frame<environment_type<Receiver>>{
          make_environment<environment_type<Receiver>>(receiver)} {}

template <class Program, class Receiver>
constexpr smd::cps::cps_frame<Program, Receiver>::cps_frame(Receiver receiver)
    : detail::cps_frame_base<Program, Receiver>{receiver},
      receiver_{std::move(receiver)} {}

template <class Program, class Receiver>
consteval auto smd::cps::cps_frame<Program, Receiver>::code() -> auto const & {
    return core_plan_of<code_tag, Program::cutting>;
}

template <class Program, class Receiver>
consteval auto smd::cps::cps_frame<Program, Receiver>::width() -> std::size_t {
    return static_cast<std::size_t>(code().width);
}

template <class Program, class Receiver>
template <int First, int Count>
constexpr auto smd::cps::cps_frame<Program, Receiver>::run_steps() noexcept
    -> diagnostic {
    return detail::run_steps<code_tag, Program::cutting, First, Count>(
        places_.data(), get_heap(detail::environment_of(receiver_)));
}

template <class Program, class Receiver>
template <int Target, int Place>
constexpr auto
smd::cps::cps_frame<Program, Receiver>::call(cps_frame &self) noexcept -> void {
    using next = cps_continuation_receiver<Program, Receiver, Target>;
    if constexpr (is_erased) {
        [[gnu::musttail]] return cps_frame::continuation::template to<next>(
            self)
            .set_value(self.places_.data() + Place);
    } else {
        [[gnu::musttail]] return next{&self}.set_value(self.places_.data() +
                                                       Place);
    }
}

template <class Program, class Receiver>
template <int Target, int Place>
constexpr auto
smd::cps::cps_frame<Program, Receiver>::hand_over(cps_frame &self) noexcept
    -> int {
    if constexpr (is_erased) {
        using next = cps_continuation_receiver<Program, Receiver, Target>;
        int after = halt;
        self.next = &after;
        cps_frame::continuation::template to<next>(self).set_value(
            self.places_.data() + Place);
        return after;
    } else if constexpr (Target == cps_return) {
        detail::complete_value(std::move(self.receiver_), self.places_[Place]);
        return halt;
    } else {
        constexpr int parameter = code().blocks[Target].parameter;
        if constexpr (parameter >= 0 && parameter != Place) {
            self.places_[parameter] = self.places_[Place];
        }
        return Target;
    }
}

template <class Program, class Receiver>
template <int Label>
constexpr auto
smd::cps::cps_frame<Program, Receiver>::run_from(cps_frame &self) noexcept
    -> void {
    static constexpr cps_block now = code().blocks[Label];
    constexpr bool connects = now.end == cps_end::perform && is_erased;
    // A serious term that is not a sender is the last step of its block.
    constexpr int count =
        now.count + (now.end == cps_end::perform && !is_erased ? 1 : 0);
    if constexpr (count != 0) {
        if (!self.template run_apart<now.first, count>()) {
            return;
        }
    }
    if constexpr (connects) {
        self.template connect_term<Label>();
        [[gnu::musttail]] return self.term->start();
    } else if constexpr (now.end == cps_end::branch) {
        if (self.template finds_nil<now.place>()) {
            [[gnu::musttail]] return call<now.when_nil, now.place>(self);
        }
        [[gnu::musttail]] return call<now.target, now.place>(self);
    } else {
        [[gnu::musttail]] return call<now.target, now.place>(self);
    }
}

template <class Program, class Receiver>
template <int Label>
constexpr auto
smd::cps::cps_frame<Program, Receiver>::run_one(cps_frame &self) noexcept
    -> int {
    static constexpr cps_block now = code().blocks[Label];
    // A serious term that is not a sender is the last step of its block.
    constexpr bool performs = now.end == cps_end::perform;
    constexpr int count = now.count + (performs && !is_erased ? 1 : 0);
    if (diagnostic const message =
            self.template run_steps<now.first, count>()) {
        detail::complete_error(std::move(self.receiver_),
                               cl::foundation::parse_error{{}, *message});
        return halt;
    }
    if constexpr (performs && is_erased) {
        int after = halt;
        self.next = &after;
        self.template connect_term<Label>();
        self.term->start();
        return after;
    } else if constexpr (now.end == cps_end::branch) {
        return self.template finds_nil<now.place>()
                   ? hand_over<now.when_nil, now.place>(self)
                   : hand_over<now.target, now.place>(self);
    } else {
        return hand_over<now.target, now.place>(self);
    }
}

template <class Program, class Receiver>
consteval auto smd::cps::cps_frame<Program, Receiver>::make_blocks() {
    return []<int... Label>(std::integer_sequence<int, Label...>) {
        if constexpr (is_looped) {
            return std::array{&cps_frame::run_one<Label>...};
        } else {
            return std::array{&cps_frame::run_from<Label>...};
        }
    }(std::make_integer_sequence<int,
                                 static_cast<int>(code().blocks.size())>{});
}

template <class Program, class Receiver>
constexpr auto smd::cps::cps_frame<Program, Receiver>::start() & noexcept
    -> void {
    if constexpr (is_looped) {
        static constexpr auto blocks = make_blocks();
        int label = 0;
        // A loop and not a scheme, for the reason `core_frame::drive` gives.
        while (label != halt) {
            label = blocks[static_cast<std::size_t>(label)](*this);
        }
    } else {
        // Naming every block here gives each the same instantiation depth;
        // see linear_program.hpp.
        constexpr auto first = make_blocks()[0];
        first(*this);
    }
}

#endif
