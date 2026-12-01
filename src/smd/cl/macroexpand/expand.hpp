// src/smd/cl/macroexpand/expand.hpp                               -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_MACROEXPAND_EXPAND_HPP
#define SRC_SMD_CL_MACROEXPAND_EXPAND_HPP

#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/reader/datum.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <initializer_list>
#include <ranges>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>

namespace smd::cl::macroexpand {

/// Expansion budgets are independent of evaluation steps and output storage.
struct limits {
    int rewrites = 256;
};

/// Normalizes list backquotes, then expands executable host conditional macros.
/// Ordinary quoted forms and binding syntax remain opaque to host macros.
/// OutputNodes == 0 selects the input arena capacity; callers may supply more.
/// Each host macro occurrence consumes one rewrite. Capacity failures diagnose
/// output storage, list width, symbol entries or pooled name characters.
template <int OutputNodes = 0, int InputNodes, int MaxList, class SymbolTable>
[[nodiscard]] constexpr auto
expand(reader::datum_tree<InputNodes, MaxList> const &source,
       SymbolTable &symbols, limits budget = {})
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>>;

namespace detail {

template <int OutputNodes, int InputNodes, int MaxList, class SymbolTable>
[[nodiscard]] constexpr auto
expand_hosts(reader::datum_tree<InputNodes, MaxList> const &source,
             SymbolTable &symbols, limits budget)
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>>;

enum class host_macro { when, unless, conjunction, disjunction };
enum class syntax {
    quote,
    declare,
    function,
    lambda,
    defun,
    let,
    let_star,
    setq,
    defvar,
    defparameter,
    block,
    return_from
};

enum class role {
    expression,
    opaque,
    lambda_list,
    parameter,
    binding_list,
    binding,
    function_operand
};

template <class Tree>
[[nodiscard]] constexpr auto head_id(Tree const &tree, int index)
    -> symbol::symbol_id;
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto roles(Tree const &tree, Symbols const &symbols)
    -> foundation::static_vector<role, Tree{}.capacity()>;

template <class Tree, class Symbols>
struct builder {
    Tree out{};
    Symbols &symbols;
    int remaining;
    using children = typename Tree::child_list;
    [[nodiscard]] static constexpr auto pack(std::initializer_list<int> values)
        -> children;
    [[nodiscard]] constexpr auto leaf(reader::datum_atom value)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto branch(reader::datum_branch tag,
                                        children values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto named(std::string_view name)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto form(std::string_view name, children values)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto conditional(int test, int yes, int no)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto disjunction(int test, int tail)
        -> foundation::result<int>;
    [[nodiscard]] constexpr auto rewrite(host_macro op, children const &values)
        -> foundation::result<int>;
};

/// Lower one template with a scheme, stopping at comma operands.
/// Literal fragments stay unquoted until an enclosing constructor needs them.
struct fragment {
    int node = -1;
    bool evaluated = false;
    bool splice = false;
};
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto backquote(builder<Tree, Symbols> &ctx, int root)
    -> foundation::result<int>;
template <class Tree, class Symbols>
[[nodiscard]] constexpr auto
normalize_backquotes(Tree const &source, Symbols &symbols, limits budget)
    -> foundation::result<Tree>;

/// Reindex the reachable tree into left-to-right postorder, preserving I1/I2.
/// Generated parents may refer to earlier input subtrees in a different order;
/// subtree sizes and inherited offsets give each node its postorder position.
template <class Tree>
[[nodiscard]] constexpr auto source_order(Tree const &tree) -> Tree;

} // namespace detail
} // namespace smd::cl::macroexpand

// 55ebbb23-ce83-4066-9ca9-1f74480c9f15
template <class Tree>
constexpr auto smd::cl::macroexpand::detail::head_id(Tree const &tree,
                                                     int index)
    -> symbol::symbol_id {
    if (tree.is_leaf(index)) {
        return {};
    }
    auto const &branch = tree.branch(index);
    if (branch.tag != reader::datum_branch::list || branch.children.empty() ||
        !tree.is_leaf(branch.children[0])) {
        return {};
    }
    auto const *name =
        std::get_if<reader::datum_symbol>(&tree.leaf(branch.children[0]));
    return name ? name->id : symbol::symbol_id{};
}

template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::roles(Tree const &tree,
                                                   Symbols const &symbols)
    -> foundation::static_vector<role, Tree{}.capacity()> {
    constexpr std::array names{
        "QUOTE", "DECLARE", "FUNCTION", "LAMBDA",       "DEFUN", "LET",
        "LET*",  "SETQ",    "DEFVAR",   "DEFPARAMETER", "BLOCK", "RETURN-FROM"};
    std::array<symbol::symbol_id, names.size()> ids{};
    std::ranges::transform(names, ids.begin(), [&](std::string_view name) {
        auto const found = symbols.find(name);
        return found ? *found : symbol::symbol_id{};
    });
    auto const named = [&](int index, syntax op) {
        auto const id = ids[static_cast<int>(op)];
        return id.valid() && head_id(tree, index) == id;
    };
    return foundation::scan_down<role>(tree, [&](Tree const &within, int index,
                                                 role const *parent) {
        if (index == within.root()) {
            return role::expression;
        }
        if (!parent || *parent == role::opaque) {
            return role::opaque;
        }
        auto const link = within.link(index);
        int const p = link.parent;
        if (*parent == role::binding_list) {
            return role::binding;
        }
        if (*parent == role::binding || *parent == role::parameter) {
            return link.ordinal == 1 ? role::expression : role::opaque;
        }
        if (*parent == role::lambda_list) {
            return role::parameter;
        }
        if (*parent == role::function_operand && !named(p, syntax::lambda)) {
            return role::opaque;
        }
        auto const tag = within.branch(p).tag;
        if (tag == reader::datum_branch::function) {
            return role::function_operand;
        }
        if (tag != reader::datum_branch::list) {
            return role::opaque;
        }
        if (named(p, syntax::quote) || named(p, syntax::declare)) {
            return role::opaque;
        }
        if (link.ordinal == 0) {
            return within.is_leaf(index) ? role::opaque
                                         : role::function_operand;
        }
        if (named(p, syntax::function)) {
            return role::function_operand;
        }
        if (named(p, syntax::lambda)) {
            return link.ordinal == 1 ? role::lambda_list : role::expression;
        }
        if (named(p, syntax::defun)) {
            return link.ordinal == 1   ? role::opaque
                   : link.ordinal == 2 ? role::lambda_list
                                       : role::expression;
        }
        if (named(p, syntax::let) || named(p, syntax::let_star)) {
            return link.ordinal == 1 ? role::binding_list : role::expression;
        }
        if (named(p, syntax::setq)) {
            return link.ordinal % 2 == 0 ? role::expression : role::opaque;
        }
        if (named(p, syntax::defvar) || named(p, syntax::defparameter)) {
            return link.ordinal == 2 ? role::expression : role::opaque;
        }
        if (named(p, syntax::block) || named(p, syntax::return_from)) {
            return link.ordinal == 1 ? role::opaque : role::expression;
        }
        return role::expression;
    });
}

// 55ebbb23-ce83-4066-9ca9-1f74480c9f15 end

template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::pack(
    std::initializer_list<int> values) -> children {
    children result;
    result.append_range(values);
    return result;
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::leaf(
    reader::datum_atom value) -> foundation::result<int> {
    if (out.size() == out.capacity()) {
        return foundation::parse_error{{}, "macro expansion output full"};
    }
    return out.add_leaf(std::move(value));
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::branch(
    reader::datum_branch tag, children values) -> foundation::result<int> {
    if (out.size() == out.capacity()) {
        return foundation::parse_error{{}, "macro expansion output full"};
    }
    return out.add_branch(tag, std::move(values));
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::named(
    std::string_view name) -> foundation::result<int> {
    return foundation::and_then(
        symbol::intern_checked(symbols, name), [&](symbol::symbol_id id) {
            return leaf(reader::datum_atom{reader::datum_symbol{id}});
        });
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::form(
    std::string_view name, children values) -> foundation::result<int> {
    if (values.size() == values.capacity()) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    }
    return foundation::and_then(named(name), [&](int head) {
        auto all = pack({head});
        all.append_range(values);
        return branch(reader::datum_branch::list, std::move(all));
    });
}
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::conditional(int test,
                                                                  int yes,
                                                                  int no)
    -> foundation::result<int> {
    if constexpr (children{}.capacity() < 3) {
        return foundation::parse_error{{}, "macro expansion list too wide"};
    } else {
        return form("IF", pack({test, yes, no}));
    }
}
// b2207604-9847-458a-983e-c339953cf6de
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::builder<Tree, Symbols>::disjunction(int test,
                                                                  int tail)
    -> foundation::result<int> {
    if (symbols.size() == symbols.capacity() ||
        symbols.name_chars_used() + 7 > symbols.name_chars_capacity()) {
        return foundation::parse_error{
            {}, "macro expansion fresh symbol storage full"};
    }
    auto const temp = symbols.make_uninterned("OR-TEMP");
    auto const variable = [&] {
        return leaf(reader::datum_atom{reader::datum_symbol{temp}});
    };
    return foundation::and_then(variable(), [&](int binding_name) {
        return foundation::and_then(
            branch(reader::datum_branch::list, pack({binding_name, test})),
            [&](int spec) {
                return foundation::and_then(
                    branch(reader::datum_branch::list, pack({spec})),
                    [&](int bindings) {
                        return foundation::and_then(
                            variable(), [&](int reference) {
                                return foundation::and_then(
                                    variable(), [&](int result) {
                                        return foundation::and_then(
                                            conditional(reference, result,
                                                        tail),
                                            [&](int body) {
                                                return form(
                                                    "LET",
                                                    pack({bindings, body}));
                                            });
                                    });
                            });
                    });
            });
    });
}
template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::builder<Tree, Symbols>::rewrite(
    host_macro op, children const &values) -> foundation::result<int> {
    if (remaining <= 0) {
        return foundation::parse_error{
            {}, "macro expansion rewrite limit exceeded"};
    }
    --remaining;
    auto const args = values | std::views::drop(1);
    if (op == host_macro::when || op == host_macro::unless) {
        if (args.empty()) {
            return foundation::parse_error{{},
                                           "conditional macro requires a test"};
        }
        children body;
        body.append_range(args | std::views::drop(1));
        return foundation::and_then(
            form("PROGN", std::move(body)), [&](int sequence) {
                return foundation::and_then(named("NIL"), [&](int nil) {
                    return conditional(*args.begin(),
                                       op == host_macro::when ? sequence : nil,
                                       op == host_macro::when ? nil : sequence);
                });
            });
    }
    if (args.empty()) {
        return named(op == host_macro::conjunction ? "T" : "NIL");
    }
    int const last = values[values.size() - 1];
    return foundation::fold_left_short(
        args | std::views::take(args.size() - 1) | std::views::reverse, last,
        [&](int tail, int test) -> foundation::result<int> {
            if (op == host_macro::disjunction) {
                return disjunction(test, tail);
            }
            return foundation::and_then(named("NIL"), [&](int nil) {
                return conditional(test, tail, nil);
            });
        });
}

// b2207604-9847-458a-983e-c339953cf6de end

// e3bf205e-849b-4d62-9206-91df14e5a9ec
template <class Tree, class Symbols>
constexpr auto
smd::cl::macroexpand::detail::backquote(builder<Tree, Symbols> &ctx, int root)
    -> foundation::result<int> {
    using tag = reader::datum_branch;
    using parts =
        foundation::static_vector<fragment,
                                  (typename Tree::child_list{}).capacity()>;
    auto source = ctx.out;
    source.set_root(root);
    auto const active = foundation::scan_down<bool>(
        source, [](Tree const &within, int index, bool const *parent) {
            if (index == within.root())
                return true;
            if (!parent || !*parent)
                return false;
            auto const p = within.link(index).parent;
            auto const kind = within.branch(p).tag;
            return kind != tag::unquote && kind != tag::unquote_splice;
        });
    auto const expression = [&](fragment part) -> foundation::result<int> {
        return part.evaluated ? foundation::result<int>{part.node}
                              : ctx.branch(tag::quote, ctx.pack({part.node}));
    };
    // Paramorphism: literal fragments retain their original syntax index.
    auto const result = foundation::para_short<fragment>(
        source,
        [&](Tree const &, int index,
            auto const &layer) -> foundation::result<fragment> {
            if (!active[index] || source.is_leaf(index))
                return fragment{index};
            auto const &branch = std::get<foundation::branch_f<
                tag, fragment, (typename Tree::child_list{}).capacity()>>(
                layer);
            if (branch.tag == tag::unquote ||
                branch.tag == tag::unquote_splice) {
                return fragment{branch.children[0].node, true,
                                branch.tag == tag::unquote_splice};
            }
            if (branch.tag == tag::vector) {
                return foundation::parse_error{
                    {}, "vector backquote templates are not yet executable"};
            }
            if (std::ranges::none_of(branch.children,
                                     [](fragment p) { return p.evaluated; })) {
                return fragment{index};
            }
            if constexpr ((typename Tree::child_list{}).capacity() < 3) {
                return foundation::parse_error{{},
                                               "macro expansion list too wide"};
            }
            parts elements = branch.children;
            if (branch.tag == tag::quote || branch.tag == tag::function) {
                if (elements.size() == elements.capacity())
                    return foundation::parse_error{
                        {}, "macro expansion list too wide"};
                auto const head =
                    ctx.named(branch.tag == tag::quote ? "QUOTE" : "FUNCTION");
                if (!head.has_value())
                    return head.error();
                elements = {};
                elements.push_back(fragment{head.value()});
                elements.append_range(branch.children);
            }
            bool const dotted = branch.tag == tag::dotted_list;
            auto const tail = dotted ? expression(elements[elements.size() - 1])
                                     : ctx.named("NIL");
            if (dotted && elements[elements.size() - 1].splice) {
                return foundation::parse_error{
                    {}, "comma-splicing is not a dotted tail"};
            }
            return foundation::and_then(tail, [&](int final) {
                return foundation::fmap(
                    [](int node) { return fragment{node, true}; },
                    foundation::fold_left_short(
                        elements |
                            std::views::take(elements.size() -
                                             (dotted ? 1 : 0)) |
                            std::views::reverse,
                        final, [&](int cdr, fragment car) {
                            return foundation::and_then(
                                expression(car), [&](int first) {
                                    return ctx.form(car.splice ? "APPEND"
                                                               : "CONS",
                                                    ctx.pack({first, cdr}));
                                });
                        }));
            });
        });
    return foundation::and_then(
        result, [&](fragment part) -> foundation::result<int> {
            if (part.splice)
                return foundation::parse_error{
                    {}, "comma-splicing requires a list element"};
            return expression(part);
        });
}

template <class Tree, class Symbols>
constexpr auto smd::cl::macroexpand::detail::normalize_backquotes(
    Tree const &source, Symbols &symbols, limits budget)
    -> foundation::result<Tree> {
    using tag = reader::datum_branch;
    builder<Tree, Symbols> ctx{{}, symbols, budget.rewrites};
    // Inner backquotes become source before the outer template quotes them.
    auto const root = foundation::cata_short<int>(
        source, [&](auto const &layer) -> foundation::result<int> {
            if (auto const *leaf = std::get_if<reader::datum_atom>(&layer))
                return ctx.leaf(*leaf);
            auto const &branch = std::get<typename Tree::branch_type>(layer);
            if (branch.tag != tag::backquote)
                return ctx.branch(branch.tag, branch.children);
            if (ctx.remaining-- <= 0)
                return foundation::parse_error{
                    {}, "macro expansion rewrite limit exceeded"};
            return backquote(ctx, branch.children[0]);
        });
    return foundation::fmap(
        [&](int index) {
            ctx.out.set_root(index);
            return source_order(ctx.out);
        },
        root);
}

// e3bf205e-849b-4d62-9206-91df14e5a9ec end

// 054fa156-1b86-4415-9fd3-bd406d7e7bf8
template <class Tree>
constexpr auto smd::cl::macroexpand::detail::source_order(Tree const &tree)
    -> Tree {
    foundation::static_vector<int, Tree{}.capacity()> sizes;
    (void)foundation::cata<int>(tree, [&](auto const &layer) {
        int const count =
            std::holds_alternative<typename Tree::leaf_type>(layer)
                ? 1
                : 1 + std::ranges::fold_left(
                          std::get<typename Tree::branch_type>(layer).children,
                          0, std::plus<>{});
        sizes.push_back(count);
        return count;
    });
    struct position {
        bool active = false;
        int offset = 0;
    };
    auto const positions = foundation::scan_down<position>(
        tree, [&](Tree const &within, int index, position const *parent) {
            if (index == within.root()) {
                return position{true, 0};
            }
            if (!parent || !parent->active) {
                return position{};
            }
            auto const link = within.link(index);
            auto const before =
                within.branch(link.parent).children |
                std::views::take(link.ordinal) |
                std::views::transform([&](int child) { return sizes[child]; });
            return position{
                true, parent->offset +
                          std::ranges::fold_left(before, 0, std::plus<>{})};
        });
    auto order = foundation::static_vector<int, Tree{}.capacity()>::filled(
        sizes[tree.root()], -1);
    auto mapping = foundation::static_vector<int, Tree{}.capacity()>::filled(
        tree.size(), -1);
    // Scatter: inherited ranks and old indices name the receiving slots.
    std::ranges::for_each(std::views::zip(positions, sizes) |
                              std::views::enumerate,
                          [&](auto const &entry) {
                              auto const &[index, pair] = entry;
                              auto const &[position, count] = pair;
                              if (position.active) {
                                  int const rank = position.offset + count - 1;
                                  order[rank] = index;
                                  mapping[index] = rank;
                              }
                          });
    auto nodes =
        order |
        std::views::transform([&](int index) -> typename Tree::node_type {
            auto node = tree.node(index);
            if (auto *branch = std::get_if<typename Tree::branch_type>(&node)) {
                std::ranges::transform(
                    branch->children, branch->children.begin(),
                    [&](int child) { return mapping[child]; });
            }
            return node;
        });
    return Tree::from_nodes(nodes, mapping[tree.root()]);
}

// 054fa156-1b86-4415-9fd3-bd406d7e7bf8 end

template <int OutputNodes, int InputNodes, int MaxList, class SymbolTable>
constexpr auto smd::cl::macroexpand::detail::expand_hosts(
    reader::datum_tree<InputNodes, MaxList> const &source, SymbolTable &symbols,
    limits budget)
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>> {
    using tree = reader::datum_tree<OutputNodes == 0 ? InputNodes : OutputNodes,
                                    MaxList>;
    if (source.root() < 0) {
        return foundation::parse_error{{}, "macro expansion requires a root"};
    }
    auto const plans = detail::roles(source, symbols);
    constexpr std::array names{"WHEN", "UNLESS", "AND", "OR"};
    std::array<symbol::symbol_id, names.size()> hosts{};
    std::ranges::transform(names, hosts.begin(), [&](std::string_view name) {
        auto const found = symbols.find(name);
        return found ? *found : symbol::symbol_id{};
    });
    detail::builder<tree, SymbolTable> ctx{{}, symbols, budget.rewrites};
    // Paramorphism: operator position is syntax, read from the source node.
    auto const emitted = foundation::para_short<int>(
        source,
        [&](auto const &within, int index,
            auto const &layer) -> foundation::result<int> {
            if (auto const *leaf = std::get_if<reader::datum_atom>(&layer)) {
                return ctx.leaf(*leaf);
            }
            auto const &branch = std::get<typename tree::branch_type>(layer);
            if (branch.tag == reader::datum_branch::unquote ||
                branch.tag == reader::datum_branch::unquote_splice) {
                return foundation::parse_error{{}, "comma outside backquote"};
            }
            auto const id = detail::head_id(within, index);
            if (plans[index] == detail::role::expression && id.valid()) {
                auto const found = std::ranges::find(hosts, id);
                if (found != hosts.end()) {
                    return ctx.rewrite(
                        static_cast<detail::host_macro>(found - hosts.begin()),
                        branch.children);
                }
            }
            return ctx.branch(branch.tag, branch.children);
        });
    return foundation::fmap(
        [&](int root) {
            ctx.out.set_root(root);
            return ctx.remaining == budget.rewrites
                       ? ctx.out
                       : detail::source_order(ctx.out);
        },
        emitted);
}

template <int OutputNodes, int InputNodes, int MaxList, class SymbolTable>
constexpr auto smd::cl::macroexpand::expand(
    reader::datum_tree<InputNodes, MaxList> const &source, SymbolTable &symbols,
    limits budget)
    -> foundation::result<reader::datum_tree<
        OutputNodes == 0 ? InputNodes : OutputNodes, MaxList>> {
    using tree = reader::datum_tree<OutputNodes == 0 ? InputNodes : OutputNodes,
                                    MaxList>;
    int const count =
        std::ranges::count_if(source.nodes(), [](auto const &node) {
            auto const *branch = std::get_if<
                typename reader::datum_tree<InputNodes, MaxList>::branch_type>(
                &node);
            return branch && branch->tag == reader::datum_branch::backquote;
        });
    if (count == 0)
        return detail::expand_hosts<OutputNodes>(source, symbols, budget);
    if (source.size() > tree{}.capacity())
        return foundation::parse_error{{}, "macro expansion output full"};
    auto widened = tree::from_nodes(source.nodes(), source.root());
    return foundation::and_then(
        detail::normalize_backquotes(widened, symbols, budget),
        [&](tree const &normalized) {
            return detail::expand_hosts<0>(
                normalized, symbols, {.rewrites = budget.rewrites - count});
        });
}

#endif
