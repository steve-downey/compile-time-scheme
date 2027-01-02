// src/smd/cps/core_check.hpp                                         -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CORE_CHECK_HPP
#define SRC_SMD_CPS_CORE_CHECK_HPP

#include <smd/cl/core/ast.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/core_source.hpp>

#include <algorithm>
#include <functional>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

/// The check of a program in direct style, before it is converted.
///
/// What can be wrong with a program is found here, so that the conversion
/// and whatever encodes its result have nothing left to reject. An unbound
/// variable and a call of an undefined function are not wrong: they signal
/// when they are evaluated.
namespace smd::cps {

/// What is wrong with a program in direct style.
enum class core_fault : unsigned char {
    unreadable, ///< It did not read or elaborate.
    malformed,  ///< A node does not have the children that its tag needs.
    unsupported ///< A form is outside the subset.
};

/// The first thing that is wrong with a program.
struct core_problem {
    core_fault fault{};
    int node{-1}; ///< The node it is at, unless it is @c unreadable.
    /// The name of the form, or the front end's message. The name of a
    /// function belongs to the program that was checked.
    std::string_view name{};

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_problem const &, core_problem const &)
        -> bool = default;
};

/// Checks that @p program is well formed and all of it is supported.
///
/// @return The problem that evaluation would come to first, and of two at the
/// same place the one in the outer form; or empty.
template <core_capacity Capacity>
[[nodiscard]] constexpr auto
check_core(elaborated_program<Capacity> const &program)
    -> std::optional<core_problem>;

/// @p problem as one line of text.
[[nodiscard]] constexpr auto describe(core_problem const &problem)
    -> std::string;

namespace detail {

/// The children of @p branch in the order they are evaluated. A `lambda` that
/// is applied in place comes after its arguments.
template <class Tree>
[[nodiscard]] constexpr auto
evaluation_order(Tree const &tree, typename Tree::branch_type const &branch)
    -> std::vector<int>;

/// Whether the branch at @p index has the children that its tag needs, and
/// each comes before it.
template <class Tree>
[[nodiscard]] constexpr auto is_well_formed(Tree const &tree, int index)
    -> bool;

} // namespace detail

} // namespace smd::cps

template <class Tree>
constexpr auto
smd::cps::detail::evaluation_order(Tree const &tree,
                                   typename Tree::branch_type const &branch)
    -> std::vector<int> {
    std::vector<int> order(branch.children.begin(), branch.children.end());
    if (applied_lambda(tree, branch) != nullptr) {
        auto const callee = order.begin() + callee_ordinal(branch);
        std::rotate(callee, callee + 1, order.end());
    }
    return order;
}

template <class Tree>
constexpr auto smd::cps::detail::is_well_formed(Tree const &tree, int index)
    -> bool {
    auto const &branch = tree.branch(index);
    int const count = branch.children.size();
    if (!std::ranges::all_of(branch.children, [&](int child) {
            return child >= 0 && child < index;
        })) {
        return false;
    }
    if (std::holds_alternative<cl::core::core_if>(branch.tag)) {
        return count == 2 || count == 3;
    }
    if (std::holds_alternative<cl::core::core_cons>(branch.tag)) {
        return count == 2;
    }
    if (std::holds_alternative<cl::core::core_invoke>(branch.tag)) {
        return count >= 1;
    }
    if (auto const *lambda = std::get_if<cl::core::core_lambda>(&branch.tag)) {
        // The initializers are its first children, in order, and its body is
        // the last.
        auto initializers =
            lambda->bindings |
            std::views::transform(&cl::core::lambda_parameter::initializer) |
            std::views::filter([](int ordinal) { return ordinal >= 0; });
        return std::ranges::equal(initializers, std::views::iota(0, count - 1));
    }
    return true;
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::check_core(elaborated_program<Capacity> const &program)
    -> std::optional<core_problem> {
    using cl::foundation::step_status;
    auto const &tree = program.tree;
    if (program.error) {
        return core_problem{core_fault::unreadable, -1, program.error->message};
    }
    if (tree.root() < 0) {
        return core_problem{core_fault::malformed, -1, "no root"};
    }
    struct state {
        std::vector<int> waiting; ///< The next one to visit is the last.
        std::optional<core_problem> found;
    };
    state current{{tree.root()}, {}};
    (void)cl::foundation::trampoline(current, tree.size() + 1, [&](state &st) {
        if (st.waiting.empty()) {
            return step_status::done;
        }
        int const index = st.waiting.back();
        st.waiting.pop_back();
        bool const well_formed =
            tree.is_leaf(index) || detail::is_well_formed(tree, index);
        if (!well_formed) {
            st.found = {core_fault::malformed, index, "wrong children"};
            return step_status::done;
        }
        auto const name = detail::unsupported_at(program, index);
        if (!name.empty()) {
            st.found = {core_fault::unsupported, index, name};
            return step_status::done;
        }
        if (!tree.is_leaf(index)) {
            st.waiting.append_range(
                detail::evaluation_order(tree, tree.branch(index)) |
                std::views::reverse);
        }
        return step_status::running;
    });
    return current.found;
}

constexpr auto smd::cps::describe(core_problem const &problem) -> std::string {
    switch (problem.fault) {
    case core_fault::unreadable:
        return std::string{problem.name};
    case core_fault::malformed:
        return "the core tree is malformed: " + std::string{problem.name};
    case core_fault::unsupported:
        return "the compiler does not support this form: " +
               std::string{problem.name};
    }
    std::unreachable();
}

#endif
