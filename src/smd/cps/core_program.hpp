// src/smd/cps/core_program.hpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CORE_PROGRAM_HPP
#define SRC_SMD_CPS_CORE_PROGRAM_HPP

#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cps/chain.hpp>
#include <smd/cps/compile_program.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_runtime.hpp>
#include <smd/cps/core_source.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/program_tag.hpp>

#include <beman/execution/execution.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <meta>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>

/// A Common Lisp program compiled to a sender: the encoding of
/// <smd/cps/linear_program.hpp>, for the core tree and `eval::value`.
///
/// Everything inside a program is named by the program and a number, and its
/// values are in one frame. A conditional gives an instruction two
/// successors, and a builtin that signals completes the program on the error
/// channel.
namespace smd::cps {

namespace detail {

/// Runs @p Count steps in direct style, from the one at @p First, for a frame
/// at @p places. The last may be a @c perform, but none may otherwise end an
/// instruction.
/// @return The diagnostic if one of them signaled, or null.
template <program_tag Tag, cut Cut, int First, int Count, class Heap>
[[nodiscard]] constexpr auto run_steps(cl::eval::value *places,
                                       Heap &heap) noexcept -> diagnostic;

} // namespace detail

/// What a program that does not read or elaborate compiles to.
enum class malformed : unsigned char {
    diagnose, ///< A C++ error that gives the position and the problem.
    complete  ///< A sender that completes with the front end's error.
};

/// Why the program @p Tag stands for cannot be compiled, as one line of text
/// in static storage. It is empty if the program can be compiled.
template <program_tag Tag>
[[nodiscard]] consteval auto diagnose_core_program() -> std::string_view;

/// The operation state of a whole @ref core_program.
template <class Program, class Receiver>
class core_frame;

/// The program that @p Tag stands for, as a sender.
///
/// @code
/// struct answer {
///     static constexpr auto operator()() {
///         return "(let ((x 6)) (if (evenp x) (* x 7) 'odd))";
///     }
/// };
/// using program = core_program<answer>;
/// @endcode
///
/// It completes with an `eval::value`, or with the `parse_error` that the
/// machine gives for the same program, and it needs an environment that
/// answers @ref get_heap. A program with a form that the compiler does not
/// support does not compile.
///
/// @tparam Chain     How its instructions are chained together.
/// @tparam Cut       Which terms are serious.
/// @tparam Malformed What it is if its source is malformed.
template <program_tag Tag, chain Chain = chain::loop,
          cut Cut = cut::suspensions, malformed Malformed = malformed::diagnose>
struct core_program {
    static_assert(diagnose_core_program<Tag>().empty() ||
                      (Malformed == malformed::complete &&
                       elaborated_of<Tag>.error),
                  diagnose_core_program<Tag>());

    using sender_concept = beman::execution::sender_tag;
    using tag = Tag; ///< What the program does.

    /// How its instructions are chained.
    static constexpr chain chaining = Chain;
    /// Where it is cut into instructions.
    static constexpr cut cutting = Cut;

    /// How this sender completes. It is a dependent sender, because where its
    /// heap is depends on the environment.
    template <class Self, supplies_heap Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> core_completions;

    /// Binds this program to its continuation.
    template <class Receiver>
    [[nodiscard]] constexpr auto connect(Receiver receiver) const
        -> core_frame<core_program, Receiver>;
};

/// The continuation of the serious term that ends the instruction at
/// @p Index: a receiver that keeps the value it is completed with and runs
/// the next instruction, or passes an error on to the program's receiver.
template <class Program, class Receiver, int Index>
struct core_continuation {
    using receiver_concept = beman::execution::receiver_tag;

    core_frame<Program, Receiver> *frame; ///< The running program.

    // Completing the receiver can be a tail call, so no address of a local may
    // escape. The receiver is one pointer, and goes by value. The result goes
    // by reference: `eval::value` is a `std::variant`, and copying it is a
    // call that takes its address.
    constexpr auto set_value(this core_continuation self,
                             cl::eval::value const &result) noexcept -> void;
    constexpr auto set_error(this core_continuation self,
                             cl::foundation::parse_error error) noexcept
        -> void;

    /// The environment of the program's own receiver.
    [[nodiscard]] constexpr auto get_env() const noexcept
        -> decltype(detail::environment_of(std::declval<Receiver const &>()));
};

/// The frame of a running program: its receiver and its values.
///
/// A place holds an `eval::value`, which is an immediate or a handle into the
/// heap that the receiver's environment supplies.
template <class Program, class Receiver>
class core_frame {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    constexpr explicit core_frame(Receiver receiver);
    core_frame(core_frame &&) = delete;

    constexpr auto start() & noexcept -> void;

  private:
    template <class, class, int>
    friend struct core_continuation;

    static constexpr bool is_malformed =
        elaborated_of<typename Program::tag>.error.has_value();
    static constexpr int halt = -1;

    /// The program's plan. It is a function because a malformed program has
    /// none, and must not ask for one.
    [[nodiscard]] static consteval auto plan() -> auto const &;

    /// How many places the frame has.
    [[nodiscard]] static consteval auto width() -> std::size_t;

    /// Runs the steps of the instruction at @p Index that are in direct
    /// style.
    /// @return The diagnostic if one of them signaled, or null.
    template <int Index>
    [[nodiscard]] constexpr auto evaluate() noexcept -> diagnostic;

    /// Calls the builtin that ends the instruction at @p Index.
    /// @return The diagnostic if it signaled, or null.
    template <int Index>
    [[nodiscard]] constexpr auto perform() noexcept -> diagnostic;

    /// Whether the `branch` that ends the instruction at @p Index finds
    /// `nil`.
    template <int Index>
    [[nodiscard]] constexpr auto finds_nil() const noexcept -> bool;

    /// Completes the program with the diagnostic @p message.
    constexpr auto fail(char const *message) noexcept -> void;

    /// Runs the instruction at @p Index and everything after it.
    template <int Index>
    static constexpr auto run_from(core_frame &self) noexcept -> void;

    /// Runs the instruction at @p Index alone, and returns the index of the
    /// next one, or @c halt if the program has completed.
    template <int Index>
    static constexpr auto run_one(core_frame &self) noexcept -> int;

    /// Every instruction, by index.
    [[nodiscard]] static consteval auto make_instructions();

    /// Runs from the instruction at @p index until one returns @c halt.
    static constexpr auto drive(core_frame &self, int index) noexcept -> void;

    Receiver receiver_;
    std::array<cl::eval::value, width()> places_{};
};

} // namespace smd::cps

template <smd::cps::program_tag Tag>
consteval auto smd::cps::diagnose_core_program() -> std::string_view {
    if (elaborated_of<Tag>.error) {
        return std::define_static_string(
            std::string_view{compile_error{*elaborated_of<Tag>.error}.what()});
    }
    // Copied, because under `-fsanitize=undefined` GCC does not accept the
    // null test that `std::get_if` makes of the address of a static object.
    auto const program = elaborated_of<Tag>;
    auto const form = first_unsupported(program);
    if (form.empty()) {
        return {};
    }
    return std::define_static_string(
        "the compiler does not support this form: " + std::string{form});
}

template <smd::cps::program_tag Tag, smd::cps::chain Chain, smd::cps::cut Cut,
          smd::cps::malformed Malformed>
template <class Self, smd::cps::supplies_heap Env>
consteval auto
smd::cps::core_program<Tag, Chain, Cut, Malformed>::get_completion_signatures()
    -> core_completions {
    return {};
}

template <smd::cps::program_tag Tag, smd::cps::chain Chain, smd::cps::cut Cut,
          smd::cps::malformed Malformed>
template <class Receiver>
constexpr auto smd::cps::core_program<Tag, Chain, Cut, Malformed>::connect(
    Receiver receiver) const -> core_frame<core_program, Receiver> {
    return core_frame<core_program, Receiver>{std::move(receiver)};
}

template <class Program, class Receiver, int Index>
constexpr auto smd::cps::core_continuation<Program, Receiver, Index>::set_value(
    this core_continuation self, cl::eval::value const &result) noexcept
    -> void {
    using frame_type = core_frame<Program, Receiver>;
    static constexpr core_instruction done =
        frame_type::plan().instructions[Index];
    constexpr int place = frame_type::plan().steps[done.last].place;
    self.frame->places_[place] = result;
    if constexpr (Program::chaining == chain::loop) {
        frame_type::drive(*self.frame, done.next);
    } else if constexpr (Program::chaining == chain::tail_call) {
        [[gnu::musttail]] return frame_type::template run_from<done.next>(
            *self.frame);
    } else {
        frame_type::template run_from<done.next>(*self.frame);
    }
}

template <class Program, class Receiver, int Index>
constexpr auto smd::cps::core_continuation<Program, Receiver, Index>::set_error(
    this core_continuation self, cl::foundation::parse_error error) noexcept
    -> void {
    detail::complete_error(std::move(self.frame->receiver_), error);
}

template <class Program, class Receiver, int Index>
constexpr auto
smd::cps::core_continuation<Program, Receiver, Index>::get_env() const noexcept
    -> decltype(detail::environment_of(std::declval<Receiver const &>())) {
    return detail::environment_of(frame->receiver_);
}

template <class Program, class Receiver>
constexpr smd::cps::core_frame<Program, Receiver>::core_frame(Receiver receiver)
    : receiver_{std::move(receiver)} {}

template <class Program, class Receiver>
consteval auto smd::cps::core_frame<Program, Receiver>::plan() -> auto const & {
    return core_plan_of<typename Program::tag, Program::cutting>;
}

template <class Program, class Receiver>
consteval auto smd::cps::core_frame<Program, Receiver>::width() -> std::size_t {
    if constexpr (is_malformed) {
        return 0;
    } else {
        return static_cast<std::size_t>(plan().width);
    }
}

template <smd::cps::program_tag Tag, smd::cps::cut Cut, int First, int Count,
          class Heap>
constexpr auto smd::cps::detail::run_steps(cl::eval::value *places,
                                           Heap &heap) noexcept -> diagnostic {
    using enum core_step_kind;
    using cl::eval::value;
    // The plan is only read in the initializers of constants. A reference to
    // it here would put it in the executable, and so, without optimization,
    // would a constant of class type that is not static.
    static constexpr cl::eval::standard_symbols known =
        core_plan_of<Tag, Cut>.known;
    // Steps before this one are passed over.
    [[maybe_unused]] int resume = 0;
    template for (constexpr int offset :
                  std::views::iota(First, First + Count)) {
        static constexpr core_step step = core_plan_of<Tag, Cut>.steps[offset];
        if constexpr (step.guarded) {
            if (offset < resume) {
                continue;
            }
        }
        auto *const place = places + step.place;
        [[maybe_unused]] diagnostic signaled;
        if constexpr (step.kind == fixnum) {
            *place = value{cl::eval::value_fixnum{step.first}};
        } else if constexpr (step.kind == character) {
            *place =
                value{cl::eval::value_character{static_cast<char>(step.first)}};
        } else if constexpr (step.kind == symbol) {
            *place = cl::eval::symbol_value(cl::symbol::symbol_id{step.first});
        } else if constexpr (step.kind == single_float) {
            *place = value{cl::eval::value_single_float{
                static_cast<std::uint32_t>(step.first)}};
        } else if constexpr (step.kind == double_float) {
            *place = value{cl::eval::value_double_float{
                static_cast<std::uint32_t>(step.first),
                static_cast<std::uint32_t>(step.second)}};
        } else if constexpr (step.kind == string) {
            signaled = store_object(
                place, heap.make_string(std::string_view{
                           step.text, static_cast<std::size_t>(step.first)}));
        } else if constexpr (step.kind == bignum) {
            signaled = store_object(
                place, heap.make_bignum(
                           step.second != 0,
                           std::span{step.digits,
                                     static_cast<std::size_t>(step.first)}));
        } else if constexpr (step.kind == copy) {
            *place = places[step.first];
        } else if constexpr (step.kind == apply || step.kind == perform) {
            signaled = apply_in_place(step.op, place, step.first, heap, known);
        } else if constexpr (step.kind == signal) {
            signaled = step.text;
        } else if constexpr (step.kind == skip_if_nil) {
            if (cl::eval::is_false(*place, known)) {
                resume = step.target;
            }
        } else {
            static_assert(step.kind == skip);
            resume = step.target;
        }
        if constexpr (step.kind == string || step.kind == bignum ||
                      step.kind == apply || step.kind == perform ||
                      step.kind == signal) {
            if (signaled) {
                return signaled;
            }
        }
    }
    return std::nullopt;
}

template <class Program, class Receiver>
template <int Index>
constexpr auto smd::cps::core_frame<Program, Receiver>::evaluate() noexcept
    -> diagnostic {
    static constexpr core_instruction now = plan().instructions[Index];
    return detail::run_steps<typename Program::tag, Program::cutting, now.first,
                             now.count>(
        places_.data(), get_heap(detail::environment_of(receiver_)));
}

template <class Program, class Receiver>
template <int Index>
constexpr auto smd::cps::core_frame<Program, Receiver>::perform() noexcept
    -> diagnostic {
    constexpr int last = plan().instructions[Index].last;
    return detail::run_steps<typename Program::tag, Program::cutting, last, 1>(
        places_.data(), get_heap(detail::environment_of(receiver_)));
}

template <class Program, class Receiver>
template <int Index>
constexpr auto
smd::cps::core_frame<Program, Receiver>::finds_nil() const noexcept -> bool {
    constexpr int place = plan().steps[plan().instructions[Index].last].place;
    static constexpr cl::eval::standard_symbols known = plan().known;
    return cl::eval::is_false(places_[place], known);
}

template <class Program, class Receiver>
constexpr auto
smd::cps::core_frame<Program, Receiver>::fail(char const *message) noexcept
    -> void {
    detail::complete_error(std::move(receiver_),
                           cl::foundation::parse_error{{}, message});
}

template <class Program, class Receiver>
template <int Index>
constexpr auto
smd::cps::core_frame<Program, Receiver>::run_from(core_frame &self) noexcept
    -> void {
    static constexpr core_instruction now = plan().instructions[Index];
    if (diagnostic const message = self.template evaluate<Index>()) {
        self.fail(*message);
        return;
    }
    if constexpr (now.end == core_step_kind::finish) {
        detail::complete_value(std::move(self.receiver_), self.places_[0]);
    } else if constexpr (now.end == core_step_kind::branch) {
        if (self.template finds_nil<Index>()) {
            if constexpr (Program::chaining == chain::tail_call) {
                [[gnu::musttail]] return run_from<now.when_nil>(self);
            } else {
                run_from<now.when_nil>(self);
            }
        } else {
            if constexpr (Program::chaining == chain::tail_call) {
                [[gnu::musttail]] return run_from<now.next>(self);
            } else {
                run_from<now.next>(self);
            }
        }
    } else if constexpr (now.end == core_step_kind::jump) {
        if constexpr (Program::chaining == chain::tail_call) {
            [[gnu::musttail]] return run_from<now.next>(self);
        } else {
            run_from<now.next>(self);
        }
    } else {
        using next = core_continuation<Program, Receiver, Index>;
        constexpr int place = plan().steps[now.last].place;
        if (diagnostic const message = self.template perform<Index>()) {
            next{&self}.set_error(cl::foundation::parse_error{{}, *message});
            return;
        }
        if constexpr (Program::chaining == chain::tail_call) {
            [[gnu::musttail]] return next{&self}.set_value(self.places_[place]);
        } else {
            next{&self}.set_value(self.places_[place]);
        }
    }
}

template <class Program, class Receiver>
template <int Index>
constexpr auto
smd::cps::core_frame<Program, Receiver>::run_one(core_frame &self) noexcept
    -> int {
    static constexpr core_instruction now = plan().instructions[Index];
    if (diagnostic const message = self.template evaluate<Index>()) {
        self.fail(*message);
        return halt;
    }
    if constexpr (now.end == core_step_kind::finish) {
        detail::complete_value(std::move(self.receiver_), self.places_[0]);
        return halt;
    } else if constexpr (now.end == core_step_kind::branch) {
        return self.template finds_nil<Index>() ? now.when_nil : now.next;
    } else {
        // The value of a serious term is already in its place.
        if constexpr (now.end == core_step_kind::perform) {
            if (diagnostic const message = self.template perform<Index>()) {
                self.fail(*message);
                return halt;
            }
        }
        return now.next;
    }
}

template <class Program, class Receiver>
consteval auto smd::cps::core_frame<Program, Receiver>::make_instructions() {
    return []<int... Index>(std::integer_sequence<int, Index...>) {
        if constexpr (Program::chaining == chain::loop) {
            return std::array{&core_frame::run_one<Index>...};
        } else {
            return std::array{&core_frame::run_from<Index>...};
        }
    }(std::make_integer_sequence<int, plan().instruction_count>{});
}

template <class Program, class Receiver>
constexpr auto
smd::cps::core_frame<Program, Receiver>::drive(core_frame &self,
                                               int index) noexcept -> void {
    static constexpr auto instructions = make_instructions();
    // A loop and not a scheme: this is the compiled program's own run time,
    // and the foundation's trampoline must not be linked into it.
    while (index != halt) {
        index = instructions[index](self);
    }
}

template <class Program, class Receiver>
constexpr auto smd::cps::core_frame<Program, Receiver>::start() & noexcept
    -> void {
    if constexpr (is_malformed) {
        constexpr cl::foundation::source_pos where =
            elaborated_of<typename Program::tag>.error->where;
        constexpr char const *message =
            std::define_static_string(std::string_view{
                elaborated_of<typename Program::tag>.error->message});
        detail::complete_error(std::move(receiver_),
                               cl::foundation::parse_error{where, message});
    } else if constexpr (plan().instruction_count == 1) {
        run_from<0>(*this);
    } else if constexpr (Program::chaining == chain::loop) {
        drive(*this, 0);
    } else {
        // Naming every instruction here gives each the same instantiation
        // depth; see linear_program.hpp.
        constexpr auto first = make_instructions()[0];
        first(*this);
    }
}

#endif
