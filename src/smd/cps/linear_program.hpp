// src/smd/cps/linear_program.hpp                                     -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_LINEAR_PROGRAM_HPP
#define SRC_SMD_CPS_LINEAR_PROGRAM_HPP

#include <smd/cps/chain.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/linear_plan.hpp>
#include <smd/cps/operation.hpp>
#include <smd/cps/program_tag.hpp>

#include <beman/execution/execution.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <memory>
#include <new>
#include <ranges>
#include <type_traits>
#include <utility>

/// The second encoding of a compiled program: one sender type for the whole
/// program, one flat operation state, and continuations found by index.
///
/// Where <smd/cps/instructions.hpp> nests the continuation in the type, here
/// everything inside a program is named by the program and a number, so no
/// name grows with the program.
namespace smd::cps {

/// The operator `!` as a plain computation that completes at once.
struct perform_inline {};

/// The way this program performs `!`: inline, or by a sender made by calling
/// @p Host with the operand.
template <class Host>
concept performer =
    std::same_as<Host, perform_inline> ||
    (std::is_empty_v<Host> && std::default_initializable<Host> &&
     requires(Host const &host, int value) {
         { host(value) } noexcept -> beman::execution::sender;
     });

/// The program @p Tag stands for finds everything it reads in the one
/// environment @p Env, or reads nothing.
template <class Tag, class... Env>
concept suffices_for = !linear_plan_of<Tag>.reads_x ||
                       (sizeof...(Env) == 1 && (supplies_x<Env> && ...));

/// In the environment @p Env, what performs `!` always completes with one
/// `int`. An instruction has no continuation for an error or for a stop.
template <class Host, class... Env>
concept performs_in =
    std::same_as<Host, perform_inline> ||
    std::same_as<beman::execution::completion_signatures_of_t<
                     std::invoke_result_t<Host const &, int>, Env...>,
                 detail::int_completion>;

/// The operation state of a whole @ref linear_program.
template <class Program, class Receiver>
class linear_state;

/// The program that @p Tag stands for, as a sender.
///
/// @code
/// struct twice { static constexpr auto operator()() { return "(+ x x)"; } };
/// using program = linear_program<twice>;
/// @endcode
///
/// @tparam Chain How its instructions are chained together.
/// @tparam Host  What performs `!`.
template <program_tag Tag, chain Chain = chain::loop,
          performer Host = perform_inline>
struct linear_program {
    using sender_concept = beman::execution::sender_tag;

    /// What the program does.
    static constexpr auto const &plan = linear_plan_of<Tag>;
    /// How its instructions are chained.
    static constexpr chain chaining = Chain;
    /// What performs `!`.
    using host = Host;

    /// How this sender completes. A program with a free variable is a
    /// dependent sender, as in the first encoding.
    template <class Self, class... Env>
        requires suffices_for<Tag, Env...> && performs_in<Host, Env...>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> detail::int_completion;

    /// Binds this program to its continuation.
    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> linear_state<linear_program, Receiver>;
};

/// The continuation of the serious term at @p Index of a program: a receiver
/// that keeps the value it is completed with and runs the instruction at
/// `Index + 1`.
///
/// The members take the receiver by value. It is one pointer, so it travels
/// in a register, no address of a local escapes, and completing it can be a
/// tail call.
template <class Program, class Receiver, int Index>
struct continuation {
    using receiver_concept = beman::execution::receiver_tag;

    linear_state<Program, Receiver> *state; ///< The program's frame.

    constexpr auto set_value(this continuation self, int value) noexcept
        -> void;

    /// The environment of the program's own receiver.
    [[nodiscard]] constexpr auto get_env() const noexcept
        -> decltype(detail::environment_of(std::declval<Receiver const &>()));
};

namespace detail {

/// The sender a program uses for `!`.
template <class Program>
using host_sender = std::invoke_result_t<typename Program::host const &, int>;

/// The operation state of the host sender at @p Index.
template <class Program, class Receiver, int Index>
using host_state =
    beman::execution::connect_result_t<host_sender<Program>,
                                       continuation<Program, Receiver, Index>>;

/// Room in a frame for one host operation at a time.
///
/// The operation states for different indices are different types, but they
/// differ only in a receiver that is always one pointer, so the first stands
/// for all of them.
template <class Program, class Receiver>
struct host_storage {
    using first_state = host_state<Program, Receiver, 0>;
    alignas(first_state) std::array<std::byte, sizeof(first_state)> bytes;
};

/// A program that performs `!` inline needs no room.
template <class Program, class Receiver>
    requires std::same_as<typename Program::host, perform_inline>
struct host_storage<Program, Receiver> {};

} // namespace detail

/// The frame of a running program: its receiver, the results that serious
/// terms have left, and the host operation in flight.
template <class Program, class Receiver>
class linear_state {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    constexpr explicit linear_state(Receiver receiver);
    linear_state(linear_state &&) = delete;

    constexpr auto start() & noexcept -> void;

  private:
    template <class, class, int>
    friend struct continuation;

    static constexpr auto const &plan = Program::plan;
    static constexpr int instruction_count =
        static_cast<int>(plan.instructions.size());
    static constexpr bool performs_inline =
        std::same_as<typename Program::host, perform_inline>;
    static constexpr int halt = -1;

    /// The result slot of the serious term at @p Index.
    template <int Index>
    static constexpr int slot_of = plan.instructions[Index].result_slot;

    /// The value of the trivial term at @p Index.
    template <int Index>
    [[nodiscard]] constexpr auto evaluate() const noexcept -> int;

    /// The value of the free variable, or zero if the instruction at
    /// @p Index does not use it.
    template <int Index>
    [[nodiscard]] constexpr auto read_x() const noexcept -> int;

    /// Runs the instruction at @p Index and everything after it.
    template <int Index>
    static constexpr auto run_from(linear_state &self) noexcept -> void;

    /// Runs the instruction at @p Index alone, and returns the index of the
    /// next one, or @c halt if there is none to run now.
    template <int Index>
    static constexpr auto run_one(linear_state &self) noexcept -> int;

    /// Every instruction, by index.
    [[nodiscard]] static consteval auto make_instructions();

    /// Runs from the instruction at @p index until one returns @c halt.
    static constexpr auto drive(linear_state &self, int index) noexcept -> void;

    /// Starts the host sender for the serious term at @p Index. The program
    /// may have completed, and this object be gone, when it returns.
    template <int Index>
    auto start_host(int value) noexcept -> void;

    /// Ends the lifetime of the host operation at @p Index.
    template <int Index>
    auto end_host() noexcept -> void;

    Receiver receiver_;
    std::array<int, static_cast<std::size_t>(plan.slot_count)> results_;
    [[no_unique_address]] detail::host_storage<Program, Receiver> host_;
};

} // namespace smd::cps

template <smd::cps::program_tag Tag, smd::cps::chain Chain,
          smd::cps::performer Host>
template <class Self, class... Env>
    requires smd::cps::suffices_for<Tag, Env...> &&
             smd::cps::performs_in<Host, Env...>
consteval auto
smd::cps::linear_program<Tag, Chain, Host>::get_completion_signatures()
    -> detail::int_completion {
    return {};
}

template <smd::cps::program_tag Tag, smd::cps::chain Chain,
          smd::cps::performer Host>
template <class Receiver>
constexpr auto
smd::cps::linear_program<Tag, Chain, Host>::connect(Receiver receiver) const
    -> linear_state<linear_program, Receiver> {
    return linear_state<linear_program, Receiver>{std::move(receiver)};
}

template <class Program, class Receiver, int Index>
constexpr auto smd::cps::continuation<Program, Receiver, Index>::set_value(
    this continuation self, int value) noexcept -> void {
    using frame = linear_state<Program, Receiver>;
    if constexpr (!frame::performs_inline) {
        self.state->template end_host<Index>();
    }
    self.state->results_[frame::template slot_of<Index>] = value;
    if constexpr (Program::chaining == chain::loop) {
        frame::drive(*self.state, Index + 1);
    } else if constexpr (Program::chaining == chain::tail_call) {
        [[gnu::musttail]] return frame::template run_from<Index + 1>(
            *self.state);
    } else {
        frame::template run_from<Index + 1>(*self.state);
    }
}

template <class Program, class Receiver, int Index>
constexpr auto
smd::cps::continuation<Program, Receiver, Index>::get_env() const noexcept
    -> decltype(detail::environment_of(std::declval<Receiver const &>())) {
    return detail::environment_of(state->receiver_);
}

template <class Program, class Receiver>
constexpr smd::cps::linear_state<Program, Receiver>::linear_state(
    Receiver receiver)
    : receiver_{std::move(receiver)} {}

template <class Program, class Receiver>
template <int Index>
constexpr auto
smd::cps::linear_state<Program, Receiver>::evaluate() const noexcept -> int {
    // Nothing here is a function call per step. Each inlined call would leave
    // its parameters behind as debug information, and at `-O3 -g` the time
    // GCC's variable tracking takes grows much faster than their number.
    int const x = read_x<Index>();
    int scratch[plan.scratch_count];
    // The blocks are reached by index, and through the plan each time. A block
    // or an instruction with a name of its own here is stored, and the steps it
    // points at then go into the object file.
    template for (constexpr int block :
                  std::views::iota(0, plan.instructions[Index].block_count)) {
        template for (constexpr int offset : std::views::iota(
                          0, static_cast<int>(plan.instructions[Index]
                                                  .first_block[block]
                                                  .steps()
                                                  .size()))) {
            // Static, because without optimization a constant of class type
            // that is not is stored, and the step is then data.
            static constexpr trivial_step step =
                plan.instructions[Index].first_block[block].steps()[offset];
            if constexpr (step.kind == trivial_kind::literal) {
                scratch[step.place] = step.operand;
            } else if constexpr (step.kind == trivial_kind::variable) {
                scratch[step.place] = x;
            } else if constexpr (step.kind == trivial_kind::result) {
                scratch[step.place] = results_[step.operand];
            } else if constexpr (step.op == operation::add) {
                scratch[step.place] += scratch[step.place + 1];
            } else if constexpr (step.op == operation::subtract) {
                scratch[step.place] -= scratch[step.place + 1];
            } else {
                scratch[step.place] *= scratch[step.place + 1];
            }
        }
    }
    return scratch[0];
}

template <class Program, class Receiver>
template <int Index>
constexpr auto
smd::cps::linear_state<Program, Receiver>::read_x() const noexcept -> int {
    if constexpr (plan.instructions[Index].reads_x) {
        return get_x(detail::environment_of(receiver_));
    } else {
        return 0;
    }
}

template <class Program, class Receiver>
template <int Index>
constexpr auto
smd::cps::linear_state<Program, Receiver>::run_from(linear_state &self) noexcept
    -> void {
    int const value = self.template evaluate<Index>();
    if constexpr (Index + 1 == instruction_count) {
        detail::complete(std::move(self.receiver_), value);
    } else if constexpr (!performs_inline) {
        self.template start_host<Index>(value);
    } else if constexpr (Program::chaining == chain::tail_call) {
        [[gnu::musttail]] return continuation<Program, Receiver, Index>{&self}
            .set_value(value);
    } else {
        continuation<Program, Receiver, Index>{&self}.set_value(value);
    }
}

template <class Program, class Receiver>
template <int Index>
constexpr auto
smd::cps::linear_state<Program, Receiver>::run_one(linear_state &self) noexcept
    -> int {
    int const value = self.template evaluate<Index>();
    if constexpr (Index + 1 == instruction_count) {
        detail::complete(std::move(self.receiver_), value);
        return halt;
    } else if constexpr (!performs_inline) {
        // The continuation starts a loop of its own when it is completed.
        self.template start_host<Index>(value);
        return halt;
    } else {
        self.results_[slot_of<Index>] = value;
        return Index + 1;
    }
}

template <class Program, class Receiver>
consteval auto smd::cps::linear_state<Program, Receiver>::make_instructions() {
    return []<int... Index>(std::integer_sequence<int, Index...>) {
        if constexpr (Program::chaining == chain::loop) {
            return std::array{&linear_state::run_one<Index>...};
        } else {
            return std::array{&linear_state::run_from<Index>...};
        }
    }(std::make_integer_sequence<int, instruction_count>{});
}

template <class Program, class Receiver>
constexpr auto
smd::cps::linear_state<Program, Receiver>::drive(linear_state &self,
                                                 int index) noexcept -> void {
    static constexpr auto instructions = make_instructions();
    // A loop and not a scheme: this is the compiled program's own run time,
    // and the foundation's trampoline must not be linked into it.
    while (index != halt) {
        index = instructions[index](self);
    }
}

template <class Program, class Receiver>
constexpr auto smd::cps::linear_state<Program, Receiver>::start() & noexcept
    -> void {
    if constexpr (Program::chaining == chain::loop) {
        drive(*this, 0);
    } else {
        // Naming every instruction here gives each the same instantiation
        // depth. Reached only through one another, the one at index 450
        // would exceed `-ftemplate-depth`.
        constexpr auto first = make_instructions()[0];
        first(*this);
    }
}

template <class Program, class Receiver>
template <int Index>
auto smd::cps::linear_state<Program, Receiver>::start_host(int value) noexcept
    -> void {
    using state = detail::host_state<Program, Receiver, Index>;
    static_assert(sizeof(state) <= sizeof(host_) &&
                  alignof(state) <= alignof(decltype(host_)));
    auto *const operation =
        ::new (static_cast<void *>(&host_)) state(beman::execution::connect(
            typename Program::host{}(value),
            continuation<Program, Receiver, Index>{this}));
    beman::execution::start(*operation);
}

template <class Program, class Receiver>
template <int Index>
auto smd::cps::linear_state<Program, Receiver>::end_host() noexcept -> void {
    using state = detail::host_state<Program, Receiver, Index>;
    std::destroy_at(std::launder(reinterpret_cast<state *>(&host_)));
}

#endif
