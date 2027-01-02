// src/smd/cps/core_let_value.hpp                                     -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CORE_LET_VALUE_HPP
#define SRC_SMD_CPS_CORE_LET_VALUE_HPP

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_program.hpp>
#include <smd/cps/core_source.hpp>
#include <smd/cps/program_tag.hpp>

#include <beman/execution/execution.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <ranges>
#include <type_traits>
#include <utility>
#include <variant>

/// The same subset as <smd/cps/core_program.hpp>, out of Beman's `let_value`
/// and `then`, to compare the two.
///
/// Each term is a sender and `let_value` connects it to the ones after it, so
/// the type of a program contains its whole continuation. This is for small
/// programs only, and only for runtime, because Beman's algorithms are not
/// `constexpr`. The values are in one frame, and each step does what it does
/// in the other encoding, so what differs is how the steps are chained.
///
/// The standard's algorithms do not suffice. Nothing completes with a value
/// or an error according to a value, short of throwing an exception, and
/// nothing chooses between two senders of different types. Hence
/// @ref checked_steps and @ref one_of.
namespace smd::cps {

/// Runs steps that can signal, and completes with `set_value()` or with the
/// diagnostic on the error channel.
template <program_tag Tag, int First, int Count, class Heap>
struct checked_steps {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    struct state;

    cl::eval::value *places; ///< The frame.
    Heap *heap;              ///< The heap.

    /// How this sender completes.
    template <class Self, class... Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> beman::execution::completion_signatures<
            beman::execution::set_value_t(),
            beman::execution::set_error_t(cl::foundation::parse_error)>;

    /// Binds this sender to its continuation.
    template <class Receiver>
    [[nodiscard]] auto connect(Receiver receiver) const noexcept
        -> state<Receiver>;
};

/// Runs one of two senders. Both complete as @ref checked_steps does.
template <class First, class Second>
struct one_of {
    using sender_concept = beman::execution::sender_tag;

    template <class Receiver>
    class state;

    bool takes_first; ///< Whether to run @c first.
    First first;      ///< Run if so.
    Second second;    ///< Run if not.

    /// How this sender completes.
    template <class Self, class... Env>
    [[nodiscard]] static consteval auto get_completion_signatures()
        -> beman::execution::completion_signatures<
            beman::execution::set_value_t(),
            beman::execution::set_error_t(cl::foundation::parse_error)>;

    /// Binds both senders to the same continuation.
    template <class Receiver>
    [[nodiscard]] auto connect(Receiver receiver) const noexcept
        -> state<Receiver>;
};

/// The operation state of @ref checked_steps.
template <program_tag Tag, int First, int Count, class Heap>
template <class Receiver>
struct checked_steps<Tag, First, Count, Heap>::state {
    using operation_state_concept = beman::execution::operation_state_tag;

    cl::eval::value *places;
    Heap *heap;
    Receiver receiver;

    auto start() & noexcept -> void;
};

/// The operation state of @ref one_of. It has room for the larger choice.
template <class First, class Second>
template <class Receiver>
class one_of<First, Second>::state {
  public:
    using operation_state_concept = beman::execution::operation_state_tag;

    state(one_of const &chosen, Receiver receiver) noexcept;
    state(state &&) = delete;

    auto start() & noexcept -> void;

  private:
    template <class Sender>
    using operation = beman::execution::connect_result_t<Sender, Receiver>;

    std::variant<std::monostate, operation<First>, operation<Second>> running_;
};

/// The program @p Tag stands for, as a sender made of Beman's algorithms,
/// allocating in @p heap. It completes as a @ref core_program does.
template <program_tag Tag, class Heap>
[[nodiscard]] auto let_value_program(Heap &heap);

namespace detail {

/// What the lowering of one node needs to know about it.
struct node_shape {
    bool chooses{}; ///< Whether it is an `if`.
    int count{};    ///< How many children it has.
    int own{};      ///< How many steps it does itself, after its children.
    int end{};      ///< The step after its last.
    int place{};    ///< Where its value goes.
    std::array<int, cl::conformance::default_core_children> children{};
};

/// The shape of every node of the program @p Tag, where every step that can
/// signal is serious.
template <program_tag Tag>
[[nodiscard]] consteval auto make_node_shapes();

template <program_tag Tag>
inline constexpr auto node_shapes_of = make_node_shapes<Tag>();

/// Constructs from the result of a call, without moving it.
template <class Make>
struct emplace_result {
    Make make;
    operator std::invoke_result_t<Make>() && { return std::move(make)(); }
};

/// Whether any of the @p Count steps from @p First can signal.
template <program_tag Tag, int First, int Count>
[[nodiscard]] consteval auto any_step_signals() -> bool;

/// The sender for some steps after @p before has completed.
template <program_tag Tag, int First, int Count, class Before, class Heap>
[[nodiscard]] auto then_steps(Before before, cl::eval::value *places,
                              Heap &heap);

/// The sender for the children of @p Node from @p Ordinal to before @p Last,
/// after @p before has completed.
template <program_tag Tag, int Node, int Ordinal, int Last, class Before,
          class Heap>
[[nodiscard]] auto then_children(Before before, cl::eval::value *places,
                                 Heap &heap);

/// The sender for the node @p Node. It leaves the node's value in its place.
template <program_tag Tag, int Node, class Heap>
[[nodiscard]] auto lower_node(cl::eval::value *places, Heap &heap);

} // namespace detail

} // namespace smd::cps

template <smd::cps::program_tag Tag, int First, int Count, class Heap>
template <class Self, class... Env>
consteval auto
smd::cps::checked_steps<Tag, First, Count, Heap>::get_completion_signatures()
    -> beman::execution::completion_signatures<
        beman::execution::set_value_t(),
        beman::execution::set_error_t(cl::foundation::parse_error)> {
    return {};
}

template <smd::cps::program_tag Tag, int First, int Count, class Heap>
template <class Receiver>
auto smd::cps::checked_steps<Tag, First, Count, Heap>::connect(
    Receiver receiver) const noexcept -> state<Receiver> {
    return {places, heap, std::move(receiver)};
}

template <smd::cps::program_tag Tag, int First, int Count, class Heap>
template <class Receiver>
auto smd::cps::checked_steps<Tag, First, Count, Heap>::state<Receiver>::start()
    & noexcept -> void {
    if (diagnostic const message =
            detail::run_steps<Tag, cut::signals, First, Count>(places, *heap)) {
        beman::execution::set_error(std::move(receiver),
                                    cl::foundation::parse_error{{}, *message});
    } else {
        beman::execution::set_value(std::move(receiver));
    }
}

template <class First, class Second>
template <class Self, class... Env>
consteval auto smd::cps::one_of<First, Second>::get_completion_signatures()
    -> beman::execution::completion_signatures<
        beman::execution::set_value_t(),
        beman::execution::set_error_t(cl::foundation::parse_error)> {
    return {};
}

template <class First, class Second>
template <class Receiver>
auto smd::cps::one_of<First, Second>::connect(Receiver receiver) const noexcept
    -> state<Receiver> {
    return state<Receiver>{*this, std::move(receiver)};
}

template <class First, class Second>
template <class Receiver>
smd::cps::one_of<First, Second>::state<Receiver>::state(
    one_of const &chosen, Receiver receiver) noexcept {
    if (chosen.takes_first) {
        running_.template emplace<1>(detail::emplace_result{[&] {
            return beman::execution::connect(First{chosen.first},
                                             std::move(receiver));
        }});
    } else {
        running_.template emplace<2>(detail::emplace_result{[&] {
            return beman::execution::connect(Second{chosen.second},
                                             std::move(receiver));
        }});
    }
}

template <class First, class Second>
template <class Receiver>
auto smd::cps::one_of<First, Second>::state<Receiver>::start() & noexcept
    -> void {
    std::visit(
        []<class Running>(Running &running) {
            if constexpr (!std::same_as<Running, std::monostate>) {
                beman::execution::start(running);
            }
        },
        running_);
}

template <smd::cps::program_tag Tag>
consteval auto smd::cps::detail::make_node_shapes() {
    // Copied for the reason given in `write_program`.
    auto const program = elaborated_of<Tag>;
    auto const layouts = lay_out_terms<cut::signals>(program);
    auto const places = place_terms(program, layouts);
    std::array<node_shape,
               static_cast<std::size_t>(capacity_of<Tag>.core_nodes)>
        shapes{};
    std::ranges::for_each(
        std::views::iota(0, program.tree.size()), [&](int index) {
            auto &shape = shapes[static_cast<std::size_t>(index)];
            shape.end = places[index].start + layouts[index].steps;
            shape.place = places[index].place;
            shape.own = layouts[index].steps;
            if (program.tree.is_leaf(index)) {
                return;
            }
            auto const &branch = program.tree.branch(index);
            shape.chooses =
                std::holds_alternative<cl::core::core_if>(branch.tag);
            shape.count = branch.children.size();
            std::ranges::copy(branch.children, shape.children.begin());
            // What a branch does itself is one step or none, at its end. A
            // call of a `lambda` with the wrong number of arguments also
            // signals before the body, which this comparison leaves out.
            if (shape.count > 0) {
                int const last = shape.count - 1;
                shape.own -= layouts[index].children[last].start +
                             layouts[branch.children[last]].steps;
            }
        });
    return shapes;
}

template <smd::cps::program_tag Tag, int First, int Count>
consteval auto smd::cps::detail::any_step_signals() -> bool {
    using enum core_step_kind;
    auto const steps = steps_of<Tag, cut::signals>.subspan(First, Count);
    return std::ranges::any_of(steps, [](core_step const &step) {
        return step.kind == perform || step.kind == signal ||
               step.kind == string || step.kind == bignum;
    });
}

template <smd::cps::program_tag Tag, int First, int Count, class Before,
          class Heap>
auto smd::cps::detail::then_steps(Before before, cl::eval::value *places,
                                  Heap &heap) {
    namespace ex = beman::execution;
    if constexpr (Count == 0) {
        return before;
    } else if constexpr (any_step_signals<Tag, First, Count>()) {
        return std::move(before) | ex::let_value([places, &heap]() noexcept {
                   return checked_steps<Tag, First, Count, Heap>{places, &heap};
               });
    } else {
        return std::move(before) | ex::then([places, &heap]() noexcept {
                   (void)run_steps<Tag, cut::signals, First, Count>(places,
                                                                    heap);
               });
    }
}

template <smd::cps::program_tag Tag, int Node, int Ordinal, int Last,
          class Before, class Heap>
auto smd::cps::detail::then_children(Before before, cl::eval::value *places,
                                     Heap &heap) {
    namespace ex = beman::execution;
    if constexpr (Ordinal == Last) {
        return before;
    } else {
        constexpr int child = node_shapes_of<Tag>[Node].children[Ordinal];
        return then_children<Tag, Node, Ordinal + 1, Last>(
            std::move(before) | ex::let_value([places, &heap]() noexcept {
                return lower_node<Tag, child>(places, heap);
            }),
            places, heap);
    }
}

template <smd::cps::program_tag Tag, int Node, class Heap>
auto smd::cps::detail::lower_node(cl::eval::value *places, Heap &heap) {
    namespace ex = beman::execution;
    static constexpr node_shape shape = node_shapes_of<Tag>[Node];
    if constexpr (shape.chooses) {
        return then_children<Tag, Node, 0, 1>(ex::just(), places, heap) |
               ex::let_value([places, &heap]() noexcept {
                   auto const arm = [&]<int Ordinal>() {
                       if constexpr (Ordinal < shape.count) {
                           return lower_node<Tag, shape.children[Ordinal]>(
                               places, heap);
                       } else {
                           return then_steps<Tag, shape.end - 1, 1>(
                               ex::just(), places, heap);
                       }
                   };
                   return one_of{!cl::eval::is_false(places[shape.place],
                                                     elaborated_of<Tag>.known),
                                 arm.template operator()<1>(),
                                 arm.template operator()<2>()};
               });
    } else {
        return then_steps<Tag, shape.end - shape.own, shape.own>(
            then_children<Tag, Node, 0, shape.count>(ex::just(), places, heap),
            places, heap);
    }
}

template <smd::cps::program_tag Tag, class Heap>
auto smd::cps::let_value_program(Heap &heap) {
    namespace ex = beman::execution;
    static_assert(diagnose_core_program<Tag>().empty(),
                  diagnose_core_program<Tag>());
    constexpr auto width = core_plan_of<Tag, cut::signals>.width;
    return ex::just(std::array<cl::eval::value, width>{}) |
           // The standard gives the function an lvalue, and the vendored Beman
           // an rvalue. It is the operation state's own copy in either.
           ex::let_value([&heap](auto &&places) noexcept {
               constexpr int root = elaborated_of<Tag>.tree.root();
               return detail::lower_node<Tag, root>(places.data(), heap) |
                      ex::then([&places]() noexcept { return places[0]; });
           });
}

#endif
