// src/smd/cps/cps_code.hpp                                           -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CPS_CODE_HPP
#define SRC_SMD_CPS_CPS_CODE_HPP

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cps/convert_to_cps.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/cps_form.hpp>
#include <smd/cps/program_tag.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <meta>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

/// How a program in continuation-passing form is laid out in a frame.
///
/// This is the part of an encoding that does not depend on how continuations
/// are entered. Every name gets a place, and trivial terms become steps of the
/// kind that <smd/cps/core_plan.hpp> has, computed above the names.
///
/// What a frame has to hold while a continuation waits is the names that are
/// live in it, which are its free names and those of what it calls. That is
/// fewer than the names in scope, so a place is used again once the name in it
/// is not live. Going from a scope to the continuations defined in it, the
/// names that are live in a continuation have their places already, and a new
/// name needs only one that none of them has.
namespace smd::cps {

/// One continuation as code.
struct cps_block {
    int first{};               ///< Its first step.
    int count{};               ///< How many, without the serious term.
    int parameter{-1};         ///< The place of its parameter, or -1.
    cps_end end{};             ///< What it does last.
    cl::eval::builtin_op op{}; ///< For @c perform.
    int place{};               ///< Where its operands begin.
    int operand_count{};       ///< How many.
    int target{cps_return};    ///< As in @ref cps_continuation.
    int when_nil{cps_return};  ///< As in @ref cps_continuation.

    // HIDDEN FRIEND
    friend constexpr auto operator==(cps_block const &, cps_block const &)
        -> bool = default;
};

/// A whole program as code. The code of a block that ends in a serious term
/// has one more step, which applies it where its operands are.
template <std::size_t Steps, std::size_t Blocks>
struct cps_code {
    std::array<core_step, Steps> steps{};
    std::array<cps_block, Blocks> blocks{}; ///< By label.
    int width{};                            ///< Places the frame needs.
    cl::eval::standard_symbols known{};     ///< `NIL` and `T`.
};

/// For each continuation the names that are live on entry to it, in
/// increasing order: those that it or a continuation it can reach uses and
/// does not define.
[[nodiscard]] constexpr auto live_names(cps_form const &form)
    -> std::vector<std::vector<int>>;

/// Names the code of the program @p Tag when it is made from its
/// continuation-passing form and not by @ref make_core_plan.
template <program_tag Tag>
struct from_form {
    static constexpr auto operator()() -> std::string_view;
};

/// Lays out the program @p Tag stands for.
template <program_tag Tag, cut Cut>
[[nodiscard]] consteval auto make_cps_code();

/// The code of the program @p Tag stands for. It is a specialization of
/// @ref core_plan_of so that `detail::run_steps` can run its steps.
template <program_tag Tag, cut Cut>
inline constexpr auto core_plan_of<from_form<Tag>, Cut> =
    make_cps_code<Tag, Cut>();

namespace detail {

/// For each continuation the names that it uses and does not define.
[[nodiscard]] constexpr auto names_used(cps_form const &form)
    -> std::vector<std::vector<int>>;

/// The last nodes of the trivial terms in @p k: of its bindings, and then of
/// its operands.
[[nodiscard]] constexpr auto terms_of(cps_form const &form,
                                      cps_continuation const &k)
    -> std::vector<int>;

/// The labels of the continuations that can be reached, each after all that
/// it can call, except where there is a cycle.
struct cps_call_order {
    std::vector<int> labels{};
    bool has_cycle{};
};
[[nodiscard]] constexpr auto order_calls(cps_form const &form)
    -> cps_call_order;

/// Code whose size is not known yet.
struct growing_cps_code {
    std::vector<core_step> steps{};
    std::vector<cps_block> blocks{};
    int width{};
};

/// Lays out a form, one continuation after another.
class cps_layout {
  public:
    consteval explicit cps_layout(cps_form const &form);

    [[nodiscard]] consteval auto lay_out() && -> growing_cps_code;

  private:
    /// Where a node of a trivial term computes its value.
    struct node_placement {
        int place{};
        bool guarded{};  ///< Whether it is in the arm of a conditional.
        int chooser{-1}; ///< The conditional it is an operand of, or -1.
        int ordinal{};   ///< Which operand it is of that.
    };

    consteval auto lay_out_block(int label) -> void;

    /// The first place above every one of @p names.
    [[nodiscard]] consteval auto
    place_above(std::vector<int> const &names) const -> int;

    /// The first place above every name that is live in the continuation
    /// @p label, or 0 if it is the return.
    [[nodiscard]] consteval auto place_after(int label) const -> int;

    /// Where the operands at @p roots can begin.
    ///
    /// @param after The first place that is free once they are computed.
    /// @param above The first place that is free already.
    /// @param target The continuation that is given the result.
    [[nodiscard]] consteval auto choose_place(std::vector<int> const &roots,
                                              int after, int above,
                                              int target) const -> int;

    /// Whether the operands at @p roots can be computed from @p place on
    /// without one of them overwriting a name that a later one uses.
    [[nodiscard]] consteval auto can_begin_at(std::vector<int> const &roots,
                                              int place) const -> bool;

    /// Appends the steps that leave the term at @p root in @p place.
    consteval auto lay_out_term(int root, int place) -> void;

    /// Lays out the one operand of a continuation that is called or chosen.
    /// @return Its place: @p place, or the name's own if it is only a name.
    consteval auto lay_out_operand(int root, int place) -> int;

    /// Appends the step, if any, that the node at @p index needs itself.
    consteval auto append_node(int index, node_placement const &where) -> void;
    consteval auto append(core_step step) -> void;

    cps_form const &form_;
    std::vector<std::vector<int>> live_; ///< By label.
    std::vector<int> places_;            ///< By name, or -1.
    /// By label, the place of its parameter once that is chosen, or -1.
    std::vector<int> parameters_;
    growing_cps_code made_;
};

/// A @ref growing_cps_code in static storage.
struct cps_code_storage {
    std::span<core_step const> steps;
    std::span<cps_block const> blocks;
    int width;
};

/// Lays out the program @p Tag stands for.
template <program_tag Tag, cut Cut>
[[nodiscard]] consteval auto lay_out_program() -> cps_code_storage;

/// The result of @ref lay_out_program, as a constant of its own for the
/// reason given at @ref cps_form_of.
template <program_tag Tag, cut Cut>
inline constexpr cps_code_storage laid_out = lay_out_program<Tag, Cut>();

} // namespace detail

} // namespace smd::cps

template <smd::cps::program_tag Tag>
constexpr auto smd::cps::from_form<Tag>::operator()() -> std::string_view {
    return Tag{}();
}

constexpr auto smd::cps::detail::terms_of(cps_form const &form,
                                          cps_continuation const &k)
    -> std::vector<int> {
    std::vector<int> roots(std::from_range,
                           form.bindings | std::views::drop(k.first_binding) |
                               std::views::take(k.binding_count) |
                               std::views::transform(&cps_binding::expression));
    roots.append_range(operand_roots(form, k.operand_end, k.operand_count));
    return roots;
}

constexpr auto smd::cps::detail::names_used(cps_form const &form)
    -> std::vector<std::vector<int>> {
    std::vector<std::vector<int>> used(form.continuations.size());
    // By name, the last continuation that was found to define or use it.
    std::vector<int> seen(static_cast<std::size_t>(form.names), -1);
    std::ranges::for_each(
        std::views::iota(0, static_cast<int>(used.size())), [&](int label) {
            auto const &k = form.continuations[static_cast<std::size_t>(label)];
            auto &names = used[static_cast<std::size_t>(label)];
            auto const mark = [&](int name) {
                return std::exchange(seen[static_cast<std::size_t>(name)],
                                     label) != label;
            };
            std::ranges::for_each(
                std::views::iota(k.first_parameter,
                                 k.first_parameter + k.parameter_count),
                mark);
            std::ranges::for_each(form.bindings |
                                      std::views::drop(k.first_binding) |
                                      std::views::take(k.binding_count),
                                  mark, &cps_binding::name);
            std::ranges::for_each(terms_of(form, k), [&](int root) {
                int const size =
                    form.expressions[static_cast<std::size_t>(root)].size;
                auto const nodes = form.expressions |
                                   std::views::drop(root + 1 - size) |
                                   std::views::take(size);
                // The names that are bound inside the term, and then others.
                std::ranges::for_each(nodes, [&](cps_expression const &node) {
                    if (node.kind == cps_expression_kind::bind) {
                        mark(node.first);
                    }
                });
                std::ranges::for_each(nodes, [&](cps_expression const &node) {
                    if (node.kind == cps_expression_kind::name &&
                        mark(node.first)) {
                        names.push_back(node.first);
                    }
                });
            });
            std::ranges::sort(names);
        });
    return used;
}

constexpr auto smd::cps::detail::order_calls(cps_form const &form)
    -> cps_call_order {
    enum class state : unsigned char { unseen, open, done };
    std::size_t const count = form.continuations.size();
    std::vector<state> states(count);
    cps_call_order order;
    std::vector<int> waiting{0};
    // A label stays under what it calls until all of that is done. Each call
    // adds one label at most, and each label is looked at once more.
    (void)cl::foundation::trampoline(
        waiting, static_cast<int>(4 * count) + 1, [&](std::vector<int> &left) {
            if (left.empty()) {
                return cl::foundation::step_status::done;
            }
            int const label = left.back();
            auto &at = states[static_cast<std::size_t>(label)];
            if (at != state::unseen) {
                left.pop_back();
                if (at == state::open) {
                    at = state::done;
                    order.labels.push_back(label);
                }
                return cl::foundation::step_status::running;
            }
            at = state::open;
            std::ranges::for_each(
                called_by(form.continuations[static_cast<std::size_t>(label)]),
                [&](int called) {
                    switch (states[static_cast<std::size_t>(called)]) {
                    case state::unseen:
                        left.push_back(called);
                        break;
                    case state::open:
                        order.has_cycle = true;
                        break;
                    case state::done:
                        break;
                    }
                });
            return cl::foundation::step_status::running;
        });
    return order;
}

constexpr auto smd::cps::live_names(cps_form const &form)
    -> std::vector<std::vector<int>> {
    auto const used = detail::names_used(form);
    auto const order = detail::order_calls(form);
    std::vector<std::vector<int>> live(used.size());
    auto const defines = [&](cps_continuation const &k, int name) {
        return (name >= k.first_parameter &&
                name < k.first_parameter + k.parameter_count) ||
               std::ranges::contains(form.bindings |
                                         std::views::drop(k.first_binding) |
                                         std::views::take(k.binding_count),
                                     name, &cps_binding::name);
    };
    // Goes through them once, and says whether anything changed.
    auto const improve = [&] {
        bool changed = false;
        std::ranges::for_each(order.labels, [&](int label) {
            auto const at = static_cast<std::size_t>(label);
            auto const &k = form.continuations[at];
            std::vector<int> names = used[at];
            std::ranges::for_each(called_by(k), [&](int called) {
                std::vector<int> both;
                std::ranges::set_union(names,
                                       live[static_cast<std::size_t>(called)] |
                                           std::views::filter([&](int name) {
                                               return !defines(k, name);
                                           }),
                                       std::back_inserter(both));
                names = std::move(both);
            });
            changed = changed || names != live[at];
            live[at] = std::move(names);
        });
        return changed;
    };
    // Without a cycle what a continuation calls is complete before it.
    (void)cl::foundation::trampoline(
        live, order.has_cycle ? form.names + 2 : 1, [&](auto &) {
            return improve() ? cl::foundation::step_status::running
                             : cl::foundation::step_status::done;
        });
    return live;
}

consteval smd::cps::detail::cps_layout::cps_layout(cps_form const &form)
    : form_{form}, live_{live_names(form)},
      places_(static_cast<std::size_t>(form.names), -1),
      parameters_(form.continuations.size(), -1) {}

consteval auto smd::cps::detail::cps_layout::lay_out() && -> growing_cps_code {
    // A scope comes before the continuations defined in it, so the names that
    // are live in one have places when it is laid out.
    std::ranges::for_each(
        std::views::iota(0, static_cast<int>(form_.continuations.size())),
        [&](int label) consteval { lay_out_block(label); });
    return std::move(made_);
}

consteval auto
smd::cps::detail::cps_layout::place_above(std::vector<int> const &names) const
    -> int {
    return std::ranges::fold_left(names, 0, [&](int place, int name) {
        return std::max(place, places_[static_cast<std::size_t>(name)] + 1);
    });
}

consteval auto smd::cps::detail::cps_layout::place_after(int label) const
    -> int {
    return label < 0 ? 0 : place_above(live_[static_cast<std::size_t>(label)]);
}

consteval auto
smd::cps::detail::cps_layout::can_begin_at(std::vector<int> const &roots,
                                           int place) const -> bool {
    auto const node_at = [&](int index) -> cps_expression const & {
        return form_.expressions[static_cast<std::size_t>(index)];
    };
    auto const place_of = [&](cps_expression const &node) {
        return node.kind == cps_expression_kind::name
                   ? places_[static_cast<std::size_t>(node.first)]
                   : -1;
    };
    int const count = static_cast<int>(roots.size());
    // The operands that are a name and have its place already.
    auto const is_there = [&](int ordinal) {
        return ordinal >= 0 && ordinal < count &&
               place_of(node_at(roots[static_cast<std::size_t>(ordinal)])) ==
                   place + ordinal;
    };
    auto const ordinals = std::views::iota(0, count);
    int const last =
        std::ranges::fold_left(ordinals, -1, [&](int found, int ordinal) {
            return is_there(ordinal) ? ordinal : found;
        });
    // An operand of one node writes its own place and no other.
    bool const keeps =
        std::ranges::all_of(roots | std::views::take(std::max(last, 0)),
                            [&](int root) { return node_at(root).size == 1; });
    return keeps && std::ranges::all_of(roots, [&](int root) {
               int const size = node_at(root).size;
               return std::ranges::all_of(
                   std::views::iota(root + 1 - size, root + 1), [&](int index) {
                       int const at = place_of(node_at(index));
                       return at < place || is_there(at - place);
                   });
           });
}

consteval auto
smd::cps::detail::cps_layout::choose_place(std::vector<int> const &roots,
                                           int after, int above,
                                           int target) const -> int {
    // Where a call from elsewhere leaves the value for the same parameter.
    int const wanted =
        target < 0 ? -1 : parameters_[static_cast<std::size_t>(target)];
    if (wanted >= after && can_begin_at(roots, wanted)) {
        return wanted;
    }
    return can_begin_at(roots, after) ? after : above;
}

consteval auto smd::cps::detail::cps_layout::lay_out_block(int label) -> void {
    auto const at = static_cast<std::size_t>(label);
    auto const &k = form_.continuations[at];
    // Nothing that is live on entry is at this place or above it.
    int height = place_after(label);
    cps_block block{.first = static_cast<int>(made_.steps.size()),
                    .end = k.end,
                    .op = k.op,
                    .operand_count = k.operand_count,
                    .target = k.target,
                    .when_nil = k.when_nil};
    if (k.parameter_count != 0) {
        // Not where the first call leaves the value, if that is higher: every
        // later place would be as high, and the frame would creep upwards.
        block.parameter = height++;
        parameters_[at] = block.parameter;
        places_[static_cast<std::size_t>(k.first_parameter)] = block.parameter;
        made_.width = std::max(made_.width, height);
    }
    std::ranges::for_each(form_.bindings | std::views::drop(k.first_binding) |
                              std::views::take(k.binding_count),
                          [&](cps_binding binding) consteval {
                              lay_out_term(binding.expression, height);
                              places_[static_cast<std::size_t>(binding.name)] =
                                  height++;
                          });
    auto const roots = operand_roots(form_, k.operand_end, k.operand_count);
    int const after = std::max(place_after(k.target), place_after(k.when_nil));
    block.place = choose_place(roots, after, height, k.target);
    if (k.end != cps_end::perform) {
        block.place = lay_out_operand(roots.front(), block.place);
        block.count = static_cast<int>(made_.steps.size()) - block.first;
    } else {
        std::ranges::for_each(
            roots, [&, place = block.place](int root) mutable consteval {
                lay_out_term(root, place++);
            });
        block.count = static_cast<int>(made_.steps.size()) - block.first;
        append({.kind = core_step_kind::perform,
                .op = k.op,
                .place = block.place,
                .first = k.operand_count});
    }
    made_.blocks.push_back(block);
}

consteval auto smd::cps::detail::cps_layout::append(core_step step) -> void {
    int const needed = step.kind == core_step_kind::apply ||
                               step.kind == core_step_kind::perform
                           ? std::max(step.first, 1)
                           : 1;
    made_.width = std::max(made_.width, step.place + needed);
    made_.steps.push_back(step);
}

consteval auto smd::cps::detail::cps_layout::lay_out_operand(int root,
                                                             int place) -> int {
    auto const &node = form_.expressions[static_cast<std::size_t>(root)];
    if (node.kind == cps_expression_kind::name) {
        return places_[static_cast<std::size_t>(node.first)];
    }
    lay_out_term(root, place);
    return place;
}

consteval auto
smd::cps::detail::cps_layout::append_node(int index,
                                          node_placement const &where) -> void {
    using from = cps_expression_kind;
    auto const &node = form_.expressions[static_cast<std::size_t>(index)];
    core_step step{.guarded = where.guarded,
                   .place = where.place,
                   .first = node.first,
                   .second = node.second};
    switch (node.kind) {
    case from::fixnum:
        step.kind = core_step_kind::fixnum;
        break;
    case from::character:
        step.kind = core_step_kind::character;
        break;
    case from::symbol:
        step.kind = core_step_kind::symbol;
        break;
    case from::single_float:
        step.kind = core_step_kind::single_float;
        break;
    case from::double_float:
        step.kind = core_step_kind::double_float;
        break;
    case from::string:
        step.kind = core_step_kind::string;
        step.text = std::define_static_string(text_of(form_, node));
        step.first = node.second;
        step.second = 0;
        break;
    case from::signal:
        step.kind = core_step_kind::signal;
        step.text = std::define_static_string(text_of(form_, node));
        step.first = 0;
        step.second = 0;
        break;
    case from::bignum:
        step.kind = core_step_kind::bignum;
        step.digits = std::define_static_array(digits_of(form_, node)).data();
        step.first = node.second;
        step.second = node.negative ? 1 : 0;
        break;
    case from::name:
        step.kind = core_step_kind::copy;
        step.first = places_[static_cast<std::size_t>(node.first)];
        if (step.first == step.place) {
            return;
        }
        break;
    case from::ratio:
    case from::apply:
        step.kind = core_step_kind::apply;
        step.op =
            node.kind == from::ratio ? cl::eval::builtin_op::divide : node.op;
        step.first = node.count;
        break;
    case from::bind:
        // The value of the second operand is one place up.
        step.kind = core_step_kind::copy;
        step.first = where.place + 1;
        break;
    case from::choose:
        // The value is already where it should be.
        return;
    }
    append(step);
}

consteval auto smd::cps::detail::cps_layout::lay_out_term(int root, int place)
    -> void {
    auto const node_at = [&](int index) -> cps_expression const & {
        return form_.expressions[static_cast<std::size_t>(index)];
    };
    int const base = root + 1 - node_at(root).size;
    auto const at = [&](int index) {
        return static_cast<std::size_t>(index - base);
    };
    // From the whole term inwards, where each operand goes.
    std::vector<node_placement> placements(at(root) + 1);
    placements.back().place = place;
    std::ranges::for_each(
        std::views::iota(base, root + 1) | std::views::reverse, [&](int index) {
            auto const &node = node_at(index);
            auto const where = placements[at(index)];
            bool const chooses = node.kind == cps_expression_kind::choose;
            if (node.kind == cps_expression_kind::bind) {
                places_[static_cast<std::size_t>(node.first)] = where.place;
            }
            std::ranges::for_each(
                operand_roots(form_, index, node.count),
                [&, ordinal = 0](int operand) mutable {
                    placements[at(operand)] = {
                        .place = where.place + (chooses ? 0 : ordinal),
                        .guarded = where.guarded || (chooses && ordinal > 0),
                        .chooser = chooses ? index : -1,
                        .ordinal = ordinal};
                    ++ordinal;
                });
        });
    // For each conditional, the last step so far that has to skip ahead.
    std::vector<std::size_t> skips(placements.size());
    std::ranges::for_each(
        std::views::iota(base, root + 1), [&](int index) consteval {
            auto const where = placements[at(index)];
            // A conditional's second arm ends here.
            if (node_at(index).kind == cps_expression_kind::choose) {
                made_.steps[skips[at(index)]].target =
                    static_cast<int>(made_.steps.size());
            }
            append_node(index, where);
            if (where.chooser < 0 || where.ordinal == 2) {
                return;
            }
            auto &skip = skips[at(where.chooser)];
            auto const before = skip;
            skip = made_.steps.size();
            bool const after_test = where.ordinal == 0;
            append({.kind = after_test ? core_step_kind::skip_if_nil
                                       : core_step_kind::skip,
                    .guarded = where.guarded,
                    .place = where.place});
            if (!after_test) {
                // The second arm begins after the step that ends the first.
                made_.steps[before].target =
                    static_cast<int>(made_.steps.size());
            }
        });
}

template <smd::cps::program_tag Tag, smd::cps::cut Cut>
consteval auto smd::cps::detail::lay_out_program() -> cps_code_storage {
    auto const form = cps_form_of<Tag, Cut>.load();
    auto const made = cps_layout{form}.lay_out();
    return {std::define_static_array(made.steps),
            std::define_static_array(made.blocks), made.width};
}

template <smd::cps::program_tag Tag, smd::cps::cut Cut>
consteval auto smd::cps::make_cps_code() {
    constexpr detail::cps_code_storage from = detail::laid_out<Tag, Cut>;
    cps_code<from.steps.size(), from.blocks.size()> code{
        .width = from.width, .known = cps_form_of<Tag, Cut>.known};
    std::ranges::copy(from.steps, code.steps.begin());
    std::ranges::copy(from.blocks, code.blocks.begin());
    return code;
}

#endif
