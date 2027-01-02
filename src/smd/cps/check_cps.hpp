// src/smd/cps/check_cps.hpp                                          -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CHECK_CPS_HPP
#define SRC_SMD_CPS_CHECK_CPS_HPP

#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cps/compile_program.hpp>
#include <smd/cps/core_plan.hpp>
#include <smd/cps/cps_form.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// The check of a program in continuation-passing form.
///
/// A name is used only where it is in scope, and a continuation is called
/// only where it is in scope. Together these say that the definition of a
/// name dominates every use of it: a call of a continuation comes from inside
/// the scope it is defined in, so control cannot reach the continuation
/// without having been through the one that defines its scope.
namespace smd::cps {

/// A rule that a form has to keep.
enum class cps_rule : unsigned char {
    shape,           ///< The parts of the form refer to one another properly.
    defined_once,    ///< A name has one definition.
    name_in_scope,   ///< A name is used where its definition is visible.
    label_in_scope,  ///< A continuation is called where it is visible.
    argument_count,  ///< A call gives as many values as there are parameters.
    trivial_operand, ///< An operand contains no serious term.
    entry_mark       ///< A continuation that has to be erased is marked so.
};

/// The first rule that a form breaks.
struct cps_problem {
    cps_rule rule{};
    int label{}; ///< The continuation in which it is broken.
    int about{}; ///< The name or the label concerned, or the operand's node.

    // HIDDEN FRIEND
    friend constexpr auto operator==(cps_problem, cps_problem)
        -> bool = default;
};

/// Checks @p form, in which the serious terms are those that @p cutting says.
[[nodiscard]] constexpr auto check_cps(cps_form const &form, cut cutting)
    -> std::optional<cps_problem>;

/// @p problem as one line of text.
[[nodiscard]] constexpr auto describe(cps_problem const &problem)
    -> std::string;

/// How each continuation has to be entered.
///
/// It can be entered directly if every call of it is in the function body
/// that it belongs to. Until there are function calls and closures nothing
/// else can hold a continuation, so the calls are all there is to look at.
/// @pre every label in @p form is the label of a continuation
[[nodiscard]] constexpr auto required_entries(cps_form const &form)
    -> std::vector<cps_entry>;

/// Marks each continuation of @p form as it has to be entered.
constexpr auto mark_entries(cps_form &form) -> void;

namespace detail {

/// Whether @p cutting makes a call of @p op with @p count arguments serious.
[[nodiscard]] constexpr auto is_serious(cut cutting, cl::eval::builtin_op op,
                                        int count) -> bool;

/// Whether everything in @p form that is a position, a size or a count is one
/// that exists.
/// @return The label of the first continuation with something that is not.
[[nodiscard]] constexpr auto find_bad_shape(cps_form const &form)
    -> std::optional<cps_problem>;

/// The checker as a walk over the tree of scopes.
class cps_checker {
  public:
    constexpr cps_checker(cps_form const &form, cut cutting);

    /// @pre the form has a good shape
    [[nodiscard]] constexpr auto check() && -> std::optional<cps_problem>;

  private:
    constexpr auto enter(int label) -> void;
    constexpr auto leave(int label) -> void;

    /// Makes @p name visible, once and never again.
    constexpr auto define(int name) -> void;
    /// Checks the @p count trivial terms that end before @p end.
    constexpr auto check_terms(int end, int count) -> void;
    /// Checks a call of @p target with @p given values.
    constexpr auto check_call(int target, int given) -> void;
    constexpr auto report(cps_rule rule, int about) -> void;

    /// The names that the continuation @p label defines for its scope.
    [[nodiscard]] constexpr auto defined_by(int label) const
        -> std::vector<int>;

    cps_form const &form_;
    cut cutting_;
    int label_{};                          ///< The one being checked.
    std::vector<char> defined_;            ///< By name.
    std::vector<char> visible_;            ///< By name.
    std::vector<char> open_;               ///< By label: its scope is open.
    std::vector<std::vector<int>> inside_; ///< By label: defined in it.
    std::optional<cps_problem> found_;
};

} // namespace detail

} // namespace smd::cps

constexpr auto smd::cps::detail::is_serious(cut cutting,
                                            cl::eval::builtin_op op, int count)
    -> bool {
    return cutting == cut::signals ? is_serious<cut::signals>(op, count)
                                   : is_serious<cut::suspensions>(op, count);
}

constexpr auto smd::cps::required_entries(cps_form const &form)
    -> std::vector<cps_entry> {
    std::vector<cps_entry> entries(form.continuations.size());
    std::ranges::for_each(form.continuations, [&](cps_continuation const &k) {
        std::ranges::for_each(called_by(k), [&](int label) {
            auto const at = static_cast<std::size_t>(label);
            if (form.continuations[at].body != k.body) {
                entries[at] = cps_entry::erased;
            }
        });
    });
    return entries;
}

constexpr auto smd::cps::mark_entries(cps_form &form) -> void {
    std::ranges::transform(form.continuations, required_entries(form),
                           form.continuations.begin(),
                           [](cps_continuation k, cps_entry entry) {
                               k.entry = entry;
                               return k;
                           });
}

constexpr auto smd::cps::detail::find_bad_shape(cps_form const &form)
    -> std::optional<cps_problem> {
    int const labels = static_cast<int>(form.continuations.size());
    int const nodes = static_cast<int>(form.expressions.size());
    int const bindings = static_cast<int>(form.bindings.size());
    // How many operands each kind has; a call of a builtin has any number.
    auto const operands_of = [](cps_expression const &node) {
        switch (node.kind) {
        case cps_expression_kind::apply:
            return node.count;
        case cps_expression_kind::ratio:
        case cps_expression_kind::bind:
            return 2;
        case cps_expression_kind::choose:
            return 3;
        default:
            return 0;
        }
    };
    // Whether `count` terms end just before `end`.
    auto const are_terms = [&](int end, int count) {
        if (count < 0 || end < 0 || end > nodes) {
            return false;
        }
        return std::ranges::all_of(std::views::iota(0, count), [&](int) {
            int const size =
                end == 0
                    ? 1
                    : form.expressions[static_cast<std::size_t>(end - 1)].size;
            end -= size;
            return size > 0 && end >= 0;
        });
    };
    auto const is_name = [&](int name) {
        return name >= 0 && name < form.names;
    };
    auto const node_is_bad = [&](int index) {
        auto const &node = form.expressions[static_cast<std::size_t>(index)];
        bool const names = node.kind == cps_expression_kind::name ||
                           node.kind == cps_expression_kind::bind;
        bool const spells = node.kind == cps_expression_kind::string ||
                            node.kind == cps_expression_kind::signal;
        bool const counts = node.kind == cps_expression_kind::bignum;
        auto const room = spells ? form.text.size() : form.digits.size();
        if (node.count != operands_of(node) || !are_terms(index, node.count) ||
            (names && !is_name(node.first)) ||
            ((spells || counts) &&
             (node.first < 0 || node.second < 0 ||
              static_cast<std::size_t>(node.first) +
                      static_cast<std::size_t>(node.second) >
                  room))) {
            return true;
        }
        auto const roots = operand_roots(form, index, node.count);
        return node.size !=
               std::ranges::fold_left(roots, 1, [&](int total, int root) {
                   return total +
                          form.expressions[static_cast<std::size_t>(root)].size;
               });
    };
    auto const indices = std::views::iota(0, nodes);
    if (auto const bad = std::ranges::find_if(indices, node_is_bad);
        bad != indices.end()) {
        return cps_problem{cps_rule::shape, -1, *bad};
    }
    if (labels == 0) {
        return cps_problem{cps_rule::shape, 0, 0};
    }
    auto const block_is_bad = [&](int label) {
        auto const &k = form.continuations[static_cast<std::size_t>(label)];
        auto const is_label = [&](int target) {
            return target == cps_return || (target >= 0 && target < labels);
        };
        bool const ranges_exist =
            k.parameter_count >= 0 && k.first_parameter >= 0 &&
            k.first_parameter + k.parameter_count <= form.names &&
            k.binding_count >= 0 && k.first_binding >= 0 &&
            k.first_binding + k.binding_count <= bindings;
        // Only the first continuation is in no scope, and a scope comes
        // before what is in it.
        return !ranges_exist || !is_label(k.target) || !is_label(k.when_nil) ||
               (label == 0 ? k.scope != -1 : k.scope < 0 || k.scope >= label) ||
               !are_terms(k.operand_end, k.operand_count) ||
               (k.end == cps_end::branch && k.operand_count != 1) ||
               std::ranges::any_of(form.bindings |
                                       std::views::drop(k.first_binding) |
                                       std::views::take(k.binding_count),
                                   [&](cps_binding binding) {
                                       return !is_name(binding.name) ||
                                              binding.expression < 0 ||
                                              binding.expression >= nodes;
                                   });
    };
    auto const blocks = std::views::iota(0, labels);
    auto const bad = std::ranges::find_if(blocks, block_is_bad);
    return bad == blocks.end()
               ? std::nullopt
               : std::optional{cps_problem{cps_rule::shape, *bad, *bad}};
}

constexpr smd::cps::detail::cps_checker::cps_checker(cps_form const &form,
                                                     cut cutting)
    : form_{form}, cutting_{cutting},
      defined_(static_cast<std::size_t>(form.names)),
      visible_(static_cast<std::size_t>(form.names)),
      open_(form.continuations.size()), inside_(form.continuations.size()) {
    std::ranges::for_each(
        form.continuations | std::views::drop(1),
        [&, label = 0](cps_continuation const &k) mutable {
            inside_[static_cast<std::size_t>(k.scope)].push_back(++label);
        });
}

constexpr auto
smd::cps::detail::cps_checker::check() && -> std::optional<cps_problem> {
    // A label to enter, or one to leave as a negative number.
    std::vector<int> waiting{0};
    (void)cl::foundation::trampoline(
        waiting, 2 * static_cast<int>(form_.continuations.size()) + 1,
        [&](std::vector<int> &left) {
            if (left.empty() || found_) {
                return cl::foundation::step_status::done;
            }
            int const next = left.back();
            left.pop_back();
            if (next < 0) {
                leave(-next - 1);
            } else {
                enter(next);
                left.push_back(-next - 1);
                left.append_range(inside_[static_cast<std::size_t>(next)] |
                                  std::views::reverse);
            }
            return cl::foundation::step_status::running;
        });
    auto const entries = required_entries(form_);
    std::ranges::for_each(std::views::zip(form_.continuations, entries),
                          [&, label = 0](auto const &entry) mutable {
                              auto const &[k, required] = entry;
                              label_ = label++;
                              if (required == cps_entry::erased &&
                                  k.entry != required) {
                                  report(cps_rule::entry_mark, label_);
                              }
                          });
    return found_;
}

constexpr auto smd::cps::detail::cps_checker::report(cps_rule rule, int about)
    -> void {
    if (!found_) {
        found_ = {rule, label_, about};
    }
}

constexpr auto smd::cps::detail::cps_checker::define(int name) -> void {
    auto const at = static_cast<std::size_t>(name);
    if (defined_[at] != 0) {
        report(cps_rule::defined_once, name);
    }
    defined_[at] = 1;
    visible_[at] = 1;
}

constexpr auto smd::cps::detail::cps_checker::defined_by(int label) const
    -> std::vector<int> {
    auto const &k = form_.continuations[static_cast<std::size_t>(label)];
    std::vector<int> names(
        std::from_range,
        std::views::iota(k.first_parameter,
                         k.first_parameter + k.parameter_count));
    names.append_range(form_.bindings | std::views::drop(k.first_binding) |
                       std::views::take(k.binding_count) |
                       std::views::transform(&cps_binding::name));
    return names;
}

constexpr auto smd::cps::detail::cps_checker::enter(int label) -> void {
    label_ = label;
    auto const &k = form_.continuations[static_cast<std::size_t>(label)];
    // A continuation can call itself.
    open_[static_cast<std::size_t>(label)] = 1;
    std::ranges::for_each(
        std::views::iota(k.first_parameter,
                         k.first_parameter + k.parameter_count),
        [&](int name) { define(name); });
    std::ranges::for_each(form_.bindings | std::views::drop(k.first_binding) |
                              std::views::take(k.binding_count),
                          [&](cps_binding binding) {
                              check_terms(binding.expression + 1, 1);
                              define(binding.name);
                          });
    check_terms(k.operand_end, k.operand_count);
    switch (k.end) {
    case cps_end::jump:
        check_call(k.target, k.operand_count);
        break;
    case cps_end::branch:
        check_call(k.target, 0);
        check_call(k.when_nil, 0);
        break;
    case cps_end::perform:
        check_call(k.target, 1);
        break;
    }
}

constexpr auto smd::cps::detail::cps_checker::leave(int label) -> void {
    open_[static_cast<std::size_t>(label)] = 0;
    std::ranges::for_each(defined_by(label), [&](int name) {
        visible_[static_cast<std::size_t>(name)] = 0;
    });
}

constexpr auto smd::cps::detail::cps_checker::check_call(int target, int given)
    -> void {
    if (target == cps_return) {
        // A body returns one value.
        if (given != 1) {
            report(cps_rule::argument_count, target);
        }
        return;
    }
    auto const &k = form_.continuations[static_cast<std::size_t>(target)];
    // Nothing calls the first continuation, whose scope is not a label.
    if (k.scope < 0 || open_[static_cast<std::size_t>(k.scope)] == 0) {
        report(cps_rule::label_in_scope, target);
    } else if (k.parameter_count != given) {
        report(cps_rule::argument_count, target);
    }
}

constexpr auto smd::cps::detail::cps_checker::check_terms(int end, int count)
    -> void {
    auto const node_at = [&](int index) -> cps_expression const & {
        return form_.expressions[static_cast<std::size_t>(index)];
    };
    auto const roots = operand_roots(form_, end, count);
    int const begin =
        std::ranges::fold_left(roots, end, [&](int first, int root) {
            return first - node_at(root).size;
        });
    auto const nodes = std::views::iota(begin, end);
    // The name that becomes visible before each node, or -1. A `bind` makes
    // its name visible in its second operand.
    std::vector<int> appears(static_cast<std::size_t>(end - begin), -1);
    std::ranges::for_each(nodes, [&](int index) {
        auto const &node = node_at(index);
        if (node.kind == cps_expression_kind::bind) {
            int const first = index - node_at(index - 1).size;
            appears[static_cast<std::size_t>(first - begin)] = node.first;
        }
    });
    std::ranges::for_each(nodes, [&](int index) {
        if (int const name = appears[static_cast<std::size_t>(index - begin)];
            name >= 0) {
            define(name);
        }
        auto const &node = node_at(index);
        auto const name = static_cast<std::size_t>(node.first);
        if (node.kind == cps_expression_kind::name && visible_[name] == 0) {
            report(cps_rule::name_in_scope, node.first);
        } else if (node.kind == cps_expression_kind::bind) {
            visible_[name] = 0;
        } else if (node.kind == cps_expression_kind::apply &&
                   is_serious(cutting_, node.op, node.count)) {
            report(cps_rule::trivial_operand, index);
        }
    });
}

constexpr auto smd::cps::check_cps(cps_form const &form, cut cutting)
    -> std::optional<cps_problem> {
    if (auto const bad = detail::find_bad_shape(form)) {
        return bad;
    }
    return detail::cps_checker{form, cutting}.check();
}

constexpr auto smd::cps::describe(cps_problem const &problem) -> std::string {
    std::string const where = "in k" + detail::to_decimal(problem.label) + ": ";
    std::string const about = detail::to_decimal(problem.about);
    switch (problem.rule) {
    case cps_rule::shape:
        return "the form is not put together properly near " + about;
    case cps_rule::defined_once:
        return where + "v" + about + " is defined twice";
    case cps_rule::name_in_scope:
        return where + "v" + about + " is not in scope";
    case cps_rule::label_in_scope:
        return where + "k" + about + " is not in scope";
    case cps_rule::argument_count:
        return where +
               (problem.about == cps_return ? "the return" : "k" + about) +
               " is given the wrong number of values";
    case cps_rule::trivial_operand:
        return where + "an operand contains a serious term";
    case cps_rule::entry_mark:
        return where + "k" + about +
               " has to be entered through an erased "
               "receiver and is not marked so";
    }
    std::unreachable();
}

#endif
