// src/smd/cps/two_callers.cpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// One compiled program called from two function bodies. It is built twice:
// through the facade, and with SMD_CPS_CALL_DIRECTLY connected to each
// caller's own receiver. The build counts how often the program was
// instantiated in each executable.

#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/erased_sender.hpp>
#include <smd/cps/instructions.hpp>
#include <smd/cps/linear_program.hpp>
#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>

#include <utility>

namespace ex = beman::execution;

using smd::cps::calling_frame;
using smd::cps::linear_program;
using smd::cps::linear_state;
using smd::cps::no_error;
using smd::cps::run_program;
using smd::cps::x_environment;

struct serious {
    static constexpr auto operator()() -> char const * {
        return "(+ (! (* x x)) (- (! (! 10)) (* x (! 3))))";
    }
};

using program = linear_program<serious>;

/// `caller() = Offset + program()`.
template <int Offset>
struct caller {
    using sender_concept = ex::sender_tag;

    template <class Receiver>
    class state : public calling_frame<int, no_error, x_environment> {
      public:
        using operation_state_concept = ex::operation_state_tag;

        constexpr explicit state(Receiver receiver)
            : calling_frame{smd::cps::detail::make_environment<x_environment>(
                  receiver)},
              receiver_{std::move(receiver)}
#ifdef SMD_CPS_CALL_DIRECTLY
              ,
              callee_{program{}.connect(returned{this})}
#endif
        {
        }
        state(state &&) = delete;

        constexpr auto start() & noexcept -> void {
#ifdef SMD_CPS_CALL_DIRECTLY
            callee_.start();
#else
            this->template open_call<returned>(program{});
            this->start_call();
#endif
        }

      private:
        struct returned {
            using receiver_concept = ex::receiver_tag;
            state *frame;
            constexpr auto set_value(this returned self, int value) noexcept
                -> void {
                smd::cps::detail::complete(std::move(self.frame->receiver_),
                                           Offset + value);
            }
            [[nodiscard]] constexpr auto get_env() const noexcept
                -> x_environment {
                return frame->env;
            }
        };

        Receiver receiver_;
#ifdef SMD_CPS_CALL_DIRECTLY
        linear_state<program, returned> callee_;
#endif
    };

    template <class Self, class... Env>
    static consteval auto get_completion_signatures()
        -> smd::cps::detail::int_completion {
        return {};
    }
    template <class Receiver>
    constexpr auto connect(Receiver receiver) const -> state<Receiver> {
        return state<Receiver>{std::move(receiver)};
    }
};

int main(int argc, char **) {
    x_environment const env{argc + 4};
    auto const first = run_program(caller<1>{}, env);
    auto const second = run_program(caller<2>{}, env);
    return first == 21 && second == 22 ? 0 : 1;
}
