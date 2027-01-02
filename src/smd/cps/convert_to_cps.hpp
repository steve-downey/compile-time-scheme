// src/smd/cps/convert_to_cps.hpp                                     -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CONVERT_TO_CPS_HPP
#define SRC_SMD_CPS_CONVERT_TO_CPS_HPP

#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/floating.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/topo_fold.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cps/check_cps.hpp>
#include <smd/cps/core_check.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_source.hpp>
#include <smd/cps/cps_form.hpp>
#include <smd/cps/program_tag.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <meta>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

/// The conversion of a core tree from direct style to @ref cps_form.
///
/// It decides which terms are serious, fixes the order of evaluation and
/// names what has to be named. It knows nothing of senders, and runs during
/// constant evaluation and at runtime alike.
///
/// A trivial term is named in three cases only: a variable is bound to it, it
/// has an effect or can signal and a serious term comes after it, or it is
/// evaluated for its effect. A variable bound to a constant that needs no
/// heap, or to another variable, *is* that constant or that name.
namespace smd::cps {

/// Converts @p program, with the serious terms that @p cutting says.
/// @pre `check_core(program)` finds nothing
template <core_capacity Capacity>
[[nodiscard]] constexpr auto
convert_to_cps(elaborated_program<Capacity> const &program, cut cutting)
    -> cps_form;

/// Converts the program @p Tag stands for.
template <program_tag Tag, cut Cut>
[[nodiscard]] consteval auto make_cps_form() -> cps_form_constant;

/// The form of the program @p Tag stands for. Every use shares this one
/// evaluation of the conversion. It is a constant and not a part of what is
/// made from it because `-fconstexpr-ops-limit` applies to each constant
/// expression separately.
template <program_tag Tag, cut Cut>
inline constexpr cps_form_constant cps_form_of = make_cps_form<Tag, Cut>();

namespace detail {

/// The builtin that the branch @p node calls, if it calls one.
template <core_capacity Capacity, class Branch>
[[nodiscard]] constexpr auto
operation_of(elaborated_program<Capacity> const &program, Branch const &node)
    -> std::optional<cl::eval::builtin_op>;

/// For each node, whether a serious term is evaluated in it.
template <core_capacity Capacity>
[[nodiscard]] constexpr auto
find_serious(elaborated_program<Capacity> const &program, cut cutting);

/// @p constant as a trivial term.
/// @pre it is not a handle into a heap
[[nodiscard]] constexpr auto
constant_expression(cl::eval::value const &constant) -> cps_expression;

/// The conversion as a machine.
///
/// It evaluates the program symbolically, in the order the program would be
/// evaluated. A value is a trivial term. Terms that no other term has used yet
/// are a stack, and because a term is stored in the order it is evaluated the
/// whole stack is one sequence of nodes. What is left to do is another stack,
/// so that a deeply nested program does not meet `-fconstexpr-depth`.
///
/// Every term has a destination: the stack, or a continuation that is called
/// with its value. A conditional passes its own to both arms, so nothing that
/// follows a conditional is duplicated.
template <core_capacity Capacity>
class cps_converter {
  public:
    constexpr cps_converter(elaborated_program<Capacity> const &program,
                            cut cutting);

    /// Converts the whole program.
    [[nodiscard]] constexpr auto convert() && -> cps_form;

  private:
    using tree_type = decltype(elaborated_program<Capacity>::tree);
    using branch_type = typename tree_type::branch_type;

    /// The destination that is the stack and no label.
    static constexpr int stack = -2;

    enum class task_kind : unsigned char {
        visit,    ///< Convert the term @c node for @c destination.
        constant, ///< Push `nil`.
        apply,    ///< Apply @c op to @c count terms.
        choose,   ///< Combine a test and two arms into one term.
        divide,   ///< End a block by the test of the conditional @c node.
        enter,    ///< Go on in the continuation @c destination.
        deliver,  ///< Call @c destination with the last term.
        open,     ///< Begin a scope.
        name,     ///< Name the last term, for a variable.
        discard,  ///< Keep only the effect of the last term.
        bind,     ///< Bind @c count names of the `lambda` @c node, from the
                  ///< one at @c first, to what was named last.
        close,    ///< End a scope.
        signal    ///< Push a term that signals @c message.
    };

    /// Something left to do.
    struct task {
        task_kind kind{};
        /// Whether a name is bound by the block and not inside a term.
        bool in_block{};
        cl::eval::builtin_op op{};
        int node{-1};
        int destination{stack};
        int first{};
        int count{};
        std::string_view message{};
    };

    /// A term that nothing has used yet.
    struct pending_term {
        int start{}; ///< Its first node.
        /// Whether it has to be evaluated where it is written: it can signal,
        /// or it reads, writes or allocates in the heap.
        bool anchored{};
    };

    /// What a variable stands for: a name, or a constant.
    struct variable_binding {
        cl::symbol::symbol_id variable{};
        cps_expression meaning{};
    };

    /// How long each stack was when a scope began.
    struct scope_mark {
        std::size_t environment{};
        std::size_t opened{};
    };

    /// Puts @p tasks where the first of them is done next.
    constexpr auto schedule(std::vector<task> const &tasks) -> void;

    constexpr auto perform(task const &now) -> void;
    constexpr auto visit(task const &now) -> void;
    constexpr auto visit_leaf(cl::core::core_leaf const &leaf) -> void;
    constexpr auto visit_if(task const &now, branch_type const &node) -> void;
    constexpr auto visit_call(task const &now, branch_type const &node) -> void;
    constexpr auto visit_binding(task const &now, branch_type const &node,
                                 cl::core::core_lambda const &lambda) -> void;

    /// Pushes a term of one node.
    constexpr auto push(cps_expression const &node, bool anchored = false)
        -> void;
    /// Makes one term of the last @p node.count terms.
    constexpr auto combine(cps_expression node, bool anchored = false) -> void;
    /// Pushes the literal @p leaf.
    constexpr auto push_number(cl::core::core_number const &leaf) -> void;
    /// Pushes the integer @p number.
    constexpr auto push_integer(cl::eval::bignum const &number) -> void;
    /// Pushes a term that refers to the characters @p text.
    constexpr auto push_text(cps_expression_kind kind, std::string_view text)
        -> void;
    /// Forgets the last @p count terms, but not their nodes.
    constexpr auto use(int count) -> void;
    /// Whether the last term is a name or a constant that needs no heap.
    [[nodiscard]] constexpr auto ends_in_atom() const -> bool;

    /// Binds a new name to the nodes of @p term in the current block.
    constexpr auto define(std::span<cps_expression const> term) -> int;
    /// Evaluates in the current block every pending term that has to be
    /// evaluated where it is written, except the last @p kept.
    constexpr auto settle(std::size_t kept) -> void;

    /// Adds a continuation in the scope of the current one.
    constexpr auto add_continuation(int parameters) -> int;
    /// Goes on in @p label, and pushes its parameter.
    constexpr auto enter(int label) -> void;
    /// Ends the current block, with the last @p count terms as operands.
    constexpr auto end_block(cps_end end, cl::eval::builtin_op op, int count,
                             int target, int when_nil = cps_return) -> void;

    elaborated_program<Capacity> const &program_;
    cut cutting_;
    cl::foundation::static_vector<bool, Capacity.core_nodes> serious_;
    cps_form form_;
    int current_{};
    std::vector<task> tasks_;           ///< The next is the last.
    std::vector<cps_expression> nodes_; ///< Of every pending term.
    std::vector<pending_term> pending_;
    std::size_t settled_{}; ///< The first so many are not anchored.
    std::vector<variable_binding> environment_;
    std::vector<cps_expression> named_; ///< What variables will stand for.
    std::vector<int> opened_;           ///< Names bound inside a term.
    std::vector<scope_mark> scopes_;
};

} // namespace detail

} // namespace smd::cps

template <smd::cps::core_capacity Capacity, class Branch>
constexpr auto
smd::cps::detail::operation_of(elaborated_program<Capacity> const &program,
                               Branch const &node)
    -> std::optional<cl::eval::builtin_op> {
    if (auto const *call = std::get_if<cl::core::core_call>(&node.tag)) {
        return called_builtin(program.symbols, *call);
    }
    if (std::holds_alternative<cl::core::core_cons>(node.tag)) {
        return cl::eval::builtin_op::cons;
    }
    if (std::holds_alternative<cl::core::core_vector>(node.tag)) {
        return cl::eval::builtin_op::vector_;
    }
    return std::nullopt;
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::find_serious(elaborated_program<Capacity> const &program,
                               cut cutting) {
    return cl::foundation::fold_up<bool, Capacity.core_nodes>(
        program.tree.nodes(), [&](auto const &done, auto const &node) -> bool {
            auto const *branch = std::get_if<1>(&node);
            if (branch == nullptr) {
                return false;
            }
            auto const op = operation_of(program, *branch);
            return (op && is_serious(cutting, *op, branch->children.size())) ||
                   std::ranges::any_of(branch->children,
                                       [&](int child) { return done[child]; });
        });
}

constexpr auto
smd::cps::detail::constant_expression(cl::eval::value const &constant)
    -> cps_expression {
    return std::visit(
        []<class Held>(Held const &held) -> cps_expression {
            using enum cps_expression_kind;
            if constexpr (std::same_as<Held, cl::eval::value_fixnum>) {
                return {.kind = fixnum, .first = held.value};
            } else if constexpr (std::same_as<Held,
                                              cl::eval::value_character>) {
                return {.kind = character, .first = held.value};
            } else if constexpr (std::same_as<Held, cl::eval::value_symbol>) {
                return {.kind = symbol, .first = held.id.index()};
            } else if constexpr (std::same_as<Held,
                                              cl::eval::value_single_float>) {
                return {.kind = single_float,
                        .first = static_cast<int>(held.bits)};
            } else if constexpr (std::same_as<Held,
                                              cl::eval::value_double_float>) {
                return {.kind = double_float,
                        .first = static_cast<int>(held.low),
                        .second = static_cast<int>(held.high)};
            } else {
                std::unreachable();
            }
        },
        constant);
}

template <smd::cps::core_capacity Capacity>
constexpr smd::cps::detail::cps_converter<Capacity>::cps_converter(
    elaborated_program<Capacity> const &program, cut cutting)
    : program_{program}, cutting_{cutting},
      serious_{find_serious(program, cutting)} {}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::cps_converter<Capacity>::convert() && -> cps_form {
    form_.known = program_.known;
    form_.continuations.emplace_back();
    schedule({{.kind = task_kind::visit,
               .node = program_.tree.root(),
               .destination = cps_return}});
    (void)cl::foundation::trampoline(
        *this, std::numeric_limits<int>::max(), [](cps_converter &self) {
            if (self.tasks_.empty()) {
                return cl::foundation::step_status::done;
            }
            task const now = self.tasks_.back();
            self.tasks_.pop_back();
            self.perform(now);
            return cl::foundation::step_status::running;
        });
    mark_entries(form_);
    return std::move(form_);
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::schedule(
    std::vector<task> const &tasks) -> void {
    tasks_.append_range(tasks | std::views::reverse);
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::cps_converter<Capacity>::perform(task const &now) -> void {
    using enum cps_expression_kind;
    switch (now.kind) {
    case task_kind::visit:
        visit(now);
        return;
    case task_kind::constant:
        push(constant_expression(cl::eval::nil_value(program_.known)));
        return;
    case task_kind::apply:
        if (!is_serious(cutting_, now.op, now.count)) {
            combine({.kind = apply, .op = now.op, .count = now.count},
                    can_signal(now.op, now.count));
            if (now.destination != stack) {
                end_block(cps_end::jump, {}, 1, now.destination);
            }
            return;
        }
        if (now.destination == stack) {
            int const next = add_continuation(1);
            end_block(cps_end::perform, now.op, now.count, next);
            enter(next);
        } else {
            end_block(cps_end::perform, now.op, now.count, now.destination);
        }
        return;
    case task_kind::choose:
        combine({.kind = choose, .count = 3});
        return;
    case task_kind::divide: {
        auto const &children = program_.tree.branch(now.node).children;
        int const arm = add_continuation(0);
        int const other = add_continuation(0);
        bool const joins = now.destination == stack;
        int const join = joins ? add_continuation(1) : now.destination;
        end_block(cps_end::branch, {}, 1, arm, other);
        std::vector<task> tasks{
            {.kind = task_kind::enter, .destination = arm},
            {.kind = task_kind::visit,
             .node = children[1],
             .destination = join},
            {.kind = task_kind::enter, .destination = other}};
        if (children.size() > 2) {
            tasks.push_back({.kind = task_kind::visit,
                             .node = children[2],
                             .destination = join});
        } else {
            tasks.push_back({.kind = task_kind::constant});
            tasks.push_back({.kind = task_kind::deliver, .destination = join});
        }
        if (joins) {
            tasks.push_back({.kind = task_kind::enter, .destination = join});
        }
        schedule(tasks);
        return;
    }
    case task_kind::enter:
        enter(now.destination);
        return;
    case task_kind::deliver:
        end_block(cps_end::jump, {}, 1, now.destination);
        return;
    case task_kind::open:
        scopes_.push_back({environment_.size(), opened_.size()});
        return;
    case task_kind::name:
    case task_kind::discard: {
        bool const named = now.kind == task_kind::name;
        bool const needs_name =
            named ? !ends_in_atom() : pending_.back().anchored;
        cps_expression meaning = nodes_.back();
        if (needs_name && !now.in_block) {
            // It stays where it is, and `close` binds it.
            opened_.push_back(form_.names);
            meaning = {.kind = name, .first = form_.names++};
        } else {
            if (needs_name) {
                settle(1);
                meaning = {
                    .kind = name,
                    .first = define(std::span{nodes_}.subspan(
                        static_cast<std::size_t>(pending_.back().start)))};
            }
            nodes_.resize(static_cast<std::size_t>(pending_.back().start));
            use(1);
        }
        if (named) {
            named_.push_back(meaning);
        }
        return;
    }
    case task_kind::bind: {
        auto const &lambda =
            std::get<cl::core::core_lambda>(program_.tree.branch(now.node).tag);
        auto const meanings = named_.end() - now.count;
        std::ranges::transform(
            std::views::iota(now.first, now.first + now.count),
            std::ranges::subrange(meanings, named_.end()),
            std::back_inserter(environment_),
            [&](int position, cps_expression const &meaning) {
                return variable_binding{bound_name(lambda, position), meaning};
            });
        named_.erase(meanings, named_.end());
        return;
    }
    case task_kind::close: {
        scope_mark const mark = scopes_.back();
        scopes_.pop_back();
        environment_.resize(mark.environment);
        std::ranges::for_each(
            opened_ | std::views::drop(mark.opened) | std::views::reverse,
            [&](int bound) {
                combine({.kind = bind, .count = 2, .first = bound});
            });
        opened_.resize(mark.opened);
        return;
    }
    case task_kind::signal:
        push_text(signal, now.message);
        return;
    }
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::visit(task const &now)
    -> void {
    if (!serious_[now.node] && now.destination != stack) {
        schedule(
            {{.kind = task_kind::visit, .node = now.node},
             {.kind = task_kind::deliver, .destination = now.destination}});
        return;
    }
    auto const &tree = program_.tree;
    if (tree.is_leaf(now.node)) {
        visit_leaf(tree.leaf(now.node));
        return;
    }
    auto const &node = tree.branch(now.node);
    if (std::holds_alternative<cl::core::core_if>(node.tag)) {
        visit_if(now, node);
    } else if (auto const *lambda = applied_lambda(tree, node)) {
        visit_binding(now, node, *lambda);
    } else if (!std::holds_alternative<cl::core::core_progn>(node.tag)) {
        visit_call(now, node);
    } else if (node.children.empty()) {
        schedule({{.kind = task_kind::constant}});
    } else {
        bool const in_block = serious_[now.node];
        std::vector<task> tasks{{.kind = task_kind::open}};
        std::ranges::for_each(
            node.children | std::views::take(node.children.size() - 1),
            [&](int child) {
                tasks.push_back({.kind = task_kind::visit, .node = child});
                tasks.push_back(
                    {.kind = task_kind::discard, .in_block = in_block});
            });
        tasks.push_back({.kind = task_kind::visit,
                         .node = node.children[node.children.size() - 1],
                         .destination = now.destination});
        tasks.push_back({.kind = task_kind::close});
        schedule(tasks);
    }
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::visit_if(
    task const &now, branch_type const &node) -> void {
    auto const &children = node.children;
    std::vector<task> tasks{{.kind = task_kind::visit, .node = children[0]}};
    if (std::ranges::any_of(children | std::views::drop(1),
                            [&](int arm) { return serious_[arm]; })) {
        tasks.push_back({.kind = task_kind::divide,
                         .node = now.node,
                         .destination = now.destination});
    } else {
        tasks.push_back({.kind = task_kind::visit, .node = children[1]});
        tasks.push_back(
            children.size() > 2
                ? task{.kind = task_kind::visit, .node = children[2]}
                : task{.kind = task_kind::constant});
        tasks.push_back({.kind = task_kind::choose});
        if (now.destination != stack) {
            tasks.push_back(
                {.kind = task_kind::deliver, .destination = now.destination});
        }
    }
    schedule(tasks);
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::visit_call(
    task const &now, branch_type const &node) -> void {
    auto const op = operation_of(program_, node);
    std::vector<task> tasks;
    if (!op) {
        tasks.push_back({.kind = task_kind::open});
    }
    std::ranges::for_each(node.children, [&](int child) {
        tasks.push_back({.kind = task_kind::visit, .node = child});
        if (!op) {
            tasks.push_back(
                {.kind = task_kind::discard, .in_block = serious_[now.node]});
        }
    });
    if (op) {
        tasks.push_back({.kind = task_kind::apply,
                         .op = *op,
                         .destination = now.destination,
                         .count = node.children.size()});
    } else {
        tasks.push_back(
            {.kind = task_kind::signal, .message = "undefined function"});
        tasks.push_back({.kind = task_kind::close});
        if (now.destination != stack) {
            tasks.push_back(
                {.kind = task_kind::deliver, .destination = now.destination});
        }
    }
    schedule(tasks);
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::visit_binding(
    task const &now, branch_type const &node,
    cl::core::core_lambda const &lambda) -> void {
    bool const in_block = serious_[now.node];
    int const callee = node.children[callee_ordinal(node)];
    int const given = node.children.size() - 1;
    bool const applies = given == lambda.params.size();
    std::vector<task> tasks{{.kind = task_kind::open}};
    auto const evaluate = [&](int child, bool named) {
        tasks.push_back({.kind = task_kind::visit, .node = child});
        tasks.push_back({.kind = named ? task_kind::name : task_kind::discard,
                         .in_block = in_block});
    };
    std::ranges::for_each(node.children | std::views::filter([&](int child) {
                              return child != callee;
                          }),
                          [&](int argument) { evaluate(argument, applies); });
    if (applies) {
        tasks.push_back(
            {.kind = task_kind::bind, .node = callee, .count = given});
        auto const &inside = program_.tree.branch(callee).children;
        std::ranges::for_each(inside | std::views::take(inside.size() - 1),
                              [&, position = given](int initializer) mutable {
                                  evaluate(initializer, true);
                                  tasks.push_back({.kind = task_kind::bind,
                                                   .node = callee,
                                                   .first = position++,
                                                   .count = 1});
                              });
        tasks.push_back({.kind = task_kind::visit,
                         .node = inside[inside.size() - 1],
                         .destination = now.destination});
        tasks.push_back({.kind = task_kind::close});
    } else {
        // The arguments are evaluated before the call is found impossible.
        tasks.push_back({.kind = task_kind::signal,
                         .message = "wrong number of arguments"});
        tasks.push_back({.kind = task_kind::close});
        if (now.destination != stack) {
            tasks.push_back(
                {.kind = task_kind::deliver, .destination = now.destination});
        }
    }
    schedule(tasks);
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::visit_leaf(
    cl::core::core_leaf const &leaf) -> void {
    if (auto const *number = std::get_if<cl::core::core_number>(&leaf)) {
        push_number(*number);
        return;
    }
    if (auto const *text = std::get_if<cl::core::core_string>(&leaf)) {
        push_text(cps_expression_kind::string, text->view());
        return;
    }
    if (auto const *variable = std::get_if<cl::core::core_variable>(&leaf)) {
        // The innermost binding is the last.
        auto const inwards = environment_ | std::views::reverse;
        auto const local = std::ranges::find(inwards, variable->id,
                                             &variable_binding::variable);
        if (!variable->special && local != inwards.end()) {
            push((*local).meaning);
        } else if (auto const global = global_value(program_, variable->id)) {
            push(constant_expression(*global));
        } else {
            push_text(cps_expression_kind::signal, "unbound variable");
        }
        return;
    }
    push(constant_expression(std::visit(
        [known =
             program_.known]<class Leaf>(Leaf const &held) -> cl::eval::value {
            if constexpr (std::same_as<Leaf, cl::core::core_fixnum>) {
                return cl::eval::value_fixnum{held.value};
            } else if constexpr (std::same_as<Leaf, cl::core::core_character>) {
                return cl::eval::value_character{held.value};
            } else if constexpr (std::same_as<Leaf, cl::core::core_keyword> ||
                                 std::same_as<Leaf,
                                              cl::core::core_quoted_symbol>) {
                return cl::eval::symbol_value(held.id);
            } else if constexpr (std::same_as<Leaf, cl::core::core_nil>) {
                return cl::eval::nil_value(known);
            } else if constexpr (std::same_as<Leaf, cl::core::core_t>) {
                return cl::eval::symbol_value(known.t);
            } else {
                std::unreachable();
            }
        },
        leaf)));
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::cps_converter<Capacity>::push(cps_expression const &node,
                                                bool anchored) -> void {
    pending_.push_back({static_cast<int>(nodes_.size()), anchored});
    nodes_.push_back(node);
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::cps_converter<Capacity>::combine(cps_expression node,
                                                   bool anchored) -> void {
    auto const operands = pending_.end() - node.count;
    int const start =
        node.count == 0 ? static_cast<int>(nodes_.size()) : operands->start;
    anchored = anchored || std::ranges::any_of(
                               std::ranges::subrange(operands, pending_.end()),
                               &pending_term::anchored);
    node.size = static_cast<int>(nodes_.size()) - start + 1;
    use(node.count);
    pending_.push_back({start, anchored});
    nodes_.push_back(node);
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::push_number(
    cl::core::core_number const &leaf) -> void {
    // The diagnostics are the ones the machine gives.
    if (leaf.floating) {
        if (auto const read = cl::eval::parse_float(leaf.view())) {
            push(constant_expression(cl::eval::detail::float_value(*read)));
        } else {
            push_text(cps_expression_kind::signal,
                      "float literal is too large");
        }
        return;
    }
    auto const exact = literal_rational(leaf);
    if (!exact) {
        push_text(cps_expression_kind::signal, "malformed rational literal");
        return;
    }
    push_integer(exact->numerator());
    if (!exact->is_integer()) {
        push_integer(exact->denominator());
        combine({.kind = cps_expression_kind::ratio, .count = 2}, true);
    }
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::push_integer(
    cl::eval::bignum const &number) -> void {
    if (auto const small = number.to_fixnum()) {
        push({.kind = cps_expression_kind::fixnum, .first = *small});
        return;
    }
    push({.kind = cps_expression_kind::bignum,
          .negative = number.negative(),
          .first = static_cast<int>(form_.digits.size()),
          .second = static_cast<int>(number.magnitude().size())},
         true);
    form_.digits.append_range(number.magnitude());
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::push_text(
    cps_expression_kind kind, std::string_view text) -> void {
    push({.kind = kind,
          .first = static_cast<int>(form_.text.size()),
          .second = static_cast<int>(text.size())},
         true);
    form_.text.append_range(text);
    form_.text.push_back('\0');
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::use(int count)
    -> void {
    pending_.erase(pending_.end() - count, pending_.end());
    settled_ = std::min(settled_, pending_.size());
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::ends_in_atom() const
    -> bool {
    cps_expression_kind const kind = nodes_.back().kind;
    return kind == cps_expression_kind::name ||
           kind <= cps_expression_kind::double_float;
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::define(
    std::span<cps_expression const> term) -> int {
    form_.expressions.append_range(term);
    form_.bindings.push_back(
        {form_.names, static_cast<int>(form_.expressions.size()) - 1});
    ++form_.continuations[static_cast<std::size_t>(current_)].binding_count;
    return form_.names++;
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::cps_converter<Capacity>::settle(std::size_t kept) -> void {
    std::size_t const end = pending_.size() - kept;
    std::size_t const begin = std::min(settled_, end);
    settled_ = end;
    auto const open =
        pending_ | std::views::take(end) | std::views::drop(begin);
    if (std::ranges::none_of(open, &pending_term::anchored)) {
        return;
    }
    // Everything from the first open term on is written again, with a name in
    // the place of each term that is anchored.
    std::vector<cps_expression> const old(nodes_.begin() + open.front().start,
                                          nodes_.end());
    int const base = open.front().start;
    nodes_.resize(static_cast<std::size_t>(base));
    auto const nodes_from = [&](std::size_t at) {
        int const until = at + 1 < pending_.size()
                              ? pending_[at + 1].start
                              : base + static_cast<int>(old.size());
        return std::span{old}.subspan(
            static_cast<std::size_t>(pending_[at].start - base),
            static_cast<std::size_t>(until - pending_[at].start));
    };
    std::vector<pending_term> moved;
    std::ranges::for_each(
        std::views::iota(begin, pending_.size()), [&](std::size_t at) {
            bool const anchored = pending_[at].anchored;
            moved.push_back(
                {static_cast<int>(nodes_.size()), at >= end && anchored});
            if (at < end && anchored) {
                nodes_.push_back({.kind = cps_expression_kind::name,
                                  .first = define(nodes_from(at))});
            } else {
                nodes_.append_range(nodes_from(at));
            }
        });
    std::ranges::copy(moved,
                      pending_.begin() + static_cast<std::ptrdiff_t>(begin));
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::detail::cps_converter<Capacity>::add_continuation(int parameters)
    -> int {
    form_.continuations.push_back({.first_parameter = form_.names,
                                   .parameter_count = parameters,
                                   .scope = current_});
    form_.names += parameters;
    return static_cast<int>(form_.continuations.size()) - 1;
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::enter(int label)
    -> void {
    current_ = label;
    auto &k = form_.continuations[static_cast<std::size_t>(label)];
    k.first_binding = static_cast<int>(form_.bindings.size());
    if (k.parameter_count != 0) {
        push({.kind = cps_expression_kind::name, .first = k.first_parameter});
    }
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::detail::cps_converter<Capacity>::end_block(
    cps_end end, cl::eval::builtin_op op, int count, int target, int when_nil)
    -> void {
    settle(static_cast<std::size_t>(count));
    auto const operands = pending_.end() - count;
    auto const first =
        nodes_.begin() +
        (count == 0 ? static_cast<int>(nodes_.size()) : operands->start);
    form_.expressions.append_range(std::ranges::subrange(first, nodes_.end()));
    nodes_.erase(first, nodes_.end());
    use(count);
    auto &k = form_.continuations[static_cast<std::size_t>(current_)];
    k.end = end;
    k.op = op;
    k.operand_end = static_cast<int>(form_.expressions.size());
    k.operand_count = count;
    k.target = target;
    k.when_nil = when_nil;
}

template <smd::cps::core_capacity Capacity>
constexpr auto
smd::cps::convert_to_cps(elaborated_program<Capacity> const &program,
                         cut cutting) -> cps_form {
    return detail::cps_converter<Capacity>{program, cutting}.convert();
}

template <smd::cps::program_tag Tag, smd::cps::cut Cut>
consteval auto smd::cps::make_cps_form() -> cps_form_constant {
    // Copied, because under `-fsanitize=undefined` GCC does not accept the
    // null test that `std::get_if` makes of the address of a static object.
    auto const program = elaborated_of<Tag>;
    cps_form const form = convert_to_cps(program, Cut);
    return {std::define_static_array(form.expressions),
            std::define_static_array(form.bindings),
            std::define_static_array(form.continuations),
            std::define_static_array(form.text),
            std::define_static_array(form.digits),
            form.names,
            form.known};
}

#endif
