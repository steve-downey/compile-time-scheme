// src/smd/cl/macroexpand/datum_value.hpp                          -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_MACROEXPAND_DATUM_VALUE_HPP
#define SRC_SMD_CL_MACROEXPAND_DATUM_VALUE_HPP

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/floating.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/rational.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/reader/datum.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <iterator>
#include <optional>
#include <ranges>
#include <string_view>
#include <variant>

/// The bridge a macro call crosses twice: source data becomes Lisp objects
/// in the machine heap for the macro function to inspect, and the object it
/// returns becomes source data again for the next expansion round.
///
/// Neither direction shares storage with the other side. Reflection copies
/// string characters into the heap and builds fresh cells; reification
/// copies characters into datum strings and builds fresh nodes. An
/// expansion therefore never borrows from the macro call's scratch heap
/// objects, which may be overwritten by later allocations, nor a heap
/// object from a datum tree that is about to be replaced.
namespace smd::cl::macroexpand {

/// Builds the Lisp object for the subtree of @p tree rooted at @p tree's
/// root, allocating its cells and strings in @p store.
///
/// The quote family becomes the lists ANSI reads it as, so `'x` reaches a
/// macro as `(QUOTE X)`, and `#(...)` as a fresh vector. Backquote must
/// already be normalized. Data with no executable object yet — the
/// numeric-tower literals other than fixnums — is diagnosed rather than
/// approximated.
template <class Tree, class Heap, class SymbolTable>
[[nodiscard]] constexpr auto to_value(Tree const &tree, Heap &store,
                                      SymbolTable &symbols,
                                      eval::standard_symbols known)
    -> foundation::result<eval::value>;

/// Builds the source datum for @p object, read from @p store.
///
/// The result is an independent tree in left-to-right postorder (I1 and
/// I2). Width beyond the tree's list capacity, more nodes than it holds,
/// strings longer than a datum string, and objects with no source syntax
/// such as functions are diagnosed. A circular structure exhausts the node
/// capacity and is diagnosed the same way.
template <class Tree, class Heap, class SymbolTable>
[[nodiscard]] constexpr auto
to_datum(eval::value const &object, Heap const &store,
         SymbolTable const &symbols, eval::standard_symbols known)
    -> foundation::result<Tree>;

namespace detail {

/// One pending unit of @ref to_datum's unfold: an object to visit, or a list
/// whose elements are the last results produced.
struct reify_task {
    eval::value object{};
    int width = 0;
    bool dotted = false;
    bool build = false;
    bool vector = false; ///< Builds a vector, not a list.
};

/// The list prefix of a cons chain and the object that ends it.
template <int MaxList>
struct chain {
    foundation::static_vector<eval::value, MaxList + 1> elements;
    eval::value tail;
};

template <int MaxList, class Heap>
[[nodiscard]] constexpr auto split_chain(eval::value const &head,
                                         Heap const &store) -> chain<MaxList> {
    chain<MaxList> result{{}, head};
    result.elements.append_range(store.list(head) |
                                 std::views::take(MaxList + 1));
    result.tail = std::ranges::fold_left(
        result.elements, head, [&](eval::value tail, eval::value const &) {
            return store.cell(eval::as_cons(tail)).cdr;
        });
    return result;
}

} // namespace detail
} // namespace smd::cl::macroexpand

// 8401733f-c558-4fbc-8998-e5ffe0cf4f9f
template <class Tree, class Heap, class SymbolTable>
constexpr auto smd::cl::macroexpand::to_value(Tree const &tree, Heap &store,
                                              SymbolTable &symbols,
                                              eval::standard_symbols known)
    -> foundation::result<eval::value> {
    using tag = reader::datum_branch;
    if (tree.root() < 0) {
        return foundation::parse_error{{}, "macro form requires a root"};
    }
    // Only the root's subtree becomes heap objects; other nodes stay inert.
    auto const reachable = foundation::scan_down<bool>(
        tree, [](Tree const &within, int index, bool const *parent) {
            return index == within.root() || (parent && *parent);
        });
    auto const nil = eval::nil_value(known);
    auto const atom =
        [&](reader::datum_atom const &leaf) -> foundation::result<eval::value> {
        if (auto const *n = std::get_if<reader::datum_fixnum>(&leaf))
            return eval::value{eval::value_fixnum{n->value}};
        if (auto const *s = std::get_if<reader::datum_symbol>(&leaf))
            return eval::symbol_value(s->id);
        if (auto const *k = std::get_if<reader::datum_keyword>(&leaf))
            return eval::symbol_value(k->id);
        if (auto const *c = std::get_if<reader::datum_character>(&leaf))
            return eval::value{eval::value_character{c->value}};
        if (auto const *text = std::get_if<reader::datum_string>(&leaf))
            return store.make_string(text->view());
        auto const &tower = std::get<reader::datum_tower>(leaf);
        if (tower.kind == reader::tower_kind::floating) {
            // A float reads, unless it is too large for its format.
            auto const x = eval::parse_float(tower.spelling.view());
            if (!x) {
                return foundation::parse_error{{},
                                               "float literal is too large"};
            }
            return eval::detail::float_value(*x);
        }
        // The reader found an integer outside the fixnum range or a ratio,
        // so it reads, unless its denominator is zero.
        auto const r =
            eval::rational::parse(tower.spelling.view(), tower.radix);
        if (!r) {
            return foundation::parse_error{{}, "malformed rational literal"};
        }
        return eval::detail::rational_value(*r, store);
    };
    // Paramorphism: reachability is read by the node's own index.
    return foundation::para_short<eval::value>(
        tree,
        [&](Tree const &, int index,
            auto const &layer) -> foundation::result<eval::value> {
            if (!reachable[index]) {
                return nil;
            }
            if (auto const *leaf = std::get_if<reader::datum_atom>(&layer)) {
                return atom(*leaf);
            }
            auto const &branch = std::get<foundation::branch_f<
                tag, eval::value, (typename Tree::child_list{}).capacity()>>(
                layer);
            auto const cons_onto = [&](auto const &elements, eval::value tail) {
                return foundation::fold_left_short(
                    elements | std::views::reverse, tail,
                    [&](eval::value cdr, eval::value const &car) {
                        return store.cons(car, cdr);
                    });
            };
            if (branch.tag == tag::list) {
                return cons_onto(branch.children, nil);
            }
            if (branch.tag == tag::dotted_list) {
                return cons_onto(
                    branch.children |
                        std::views::take(branch.children.size() - 1),
                    branch.children[branch.children.size() - 1]);
            }
            if (branch.tag == tag::quote || branch.tag == tag::function) {
                return foundation::and_then(
                    symbol::intern_checked(symbols, branch.tag == tag::quote
                                                        ? "QUOTE"
                                                        : "FUNCTION"),
                    [&](symbol::symbol_id head) {
                        return foundation::and_then(
                            cons_onto(branch.children, nil),
                            [&](eval::value operands) {
                                return store.cons(eval::symbol_value(head),
                                                  operands);
                            });
                    });
            }
            if (branch.tag == tag::vector) {
                return foundation::and_then(
                    cons_onto(branch.children, nil), [&](eval::value elements) {
                        return store.make_vector(std::move(elements));
                    });
            }
            return foundation::parse_error{{}, "comma outside backquote"};
        });
}
// 8401733f-c558-4fbc-8998-e5ffe0cf4f9f end

// a65ae425-b6ed-487c-881f-28c295cbee74
template <class Tree, class Heap, class SymbolTable>
constexpr auto smd::cl::macroexpand::to_datum(eval::value const &object,
                                              Heap const &store,
                                              SymbolTable const &symbols,
                                              eval::standard_symbols known)
    -> foundation::result<Tree> {
    constexpr int max_list = (typename Tree::child_list{}).capacity();
    using children = typename Tree::child_list;
    struct state {
        foundation::static_vector<detail::reify_task, Tree{}.capacity() + 1>
            work;
        foundation::static_vector<int, Tree{}.capacity()> done;
        Tree out;
        std::optional<foundation::parse_error> failure;
    };
    state current{};
    current.work.push_back(detail::reify_task{object});
    auto const full =
        foundation::parse_error{{}, "macro expansion output full"};
    auto const emit = [&](state &st, auto const &make) {
        if (st.out.size() == st.out.capacity()) {
            st.failure = full;
            return foundation::step_status::done;
        }
        st.done.push_back(make());
        return foundation::step_status::running;
    };
    auto const leaf = [&](reader::datum_atom atom) {
        return [&current, atom] { return current.out.add_leaf(atom); };
    };
    // Corecursion over the heap: each step visits one object or closes one
    // list, so a cyclic structure exhausts the output instead of the stack.
    auto const finished = foundation::trampoline(
        current, 2 * Tree{}.capacity() + 2,
        [&](state &st) -> foundation::step_status {
            if (st.work.empty()) {
                return foundation::step_status::done;
            }
            auto const task = st.work[st.work.size() - 1];
            st.work.pop_back();
            if (task.build) {
                int const count = task.width + (task.dotted ? 1 : 0);
                children parts;
                parts.append_range(st.done |
                                   std::views::drop(st.done.size() - count));
                decltype(st.done) kept;
                kept.append_range(st.done |
                                  std::views::take(st.done.size() - count));
                st.done = kept;
                return emit(st, [&] {
                    return st.out.add_branch(
                        task.vector   ? reader::datum_branch::vector
                        : task.dotted ? reader::datum_branch::dotted_list
                                      : reader::datum_branch::list,
                        parts);
                });
            }
            auto const &v = task.object;
            if (auto const *n = std::get_if<eval::value_fixnum>(&v))
                return emit(st, leaf(reader::datum_fixnum{n->value}));
            if (eval::detail::is_bignum(v) || eval::detail::is_ratio(v)) {
                // A bignum or a ratio goes back to source as the reader
                // keeps one: its decimal spelling.
                auto const r = eval::detail::rational_of(v, store);
                auto spelling = r.numerator().decimal();
                if (!r.is_integer()) {
                    spelling += '/';
                    spelling += r.denominator().decimal();
                }
                if (std::ssize(spelling) > reader::max_token_chars) {
                    st.failure = foundation::parse_error{
                        {}, "macro expansion number too long"};
                    return foundation::step_status::done;
                }
                reader::datum_tower tower{eval::detail::is_ratio(v)
                                              ? reader::tower_kind::ratio
                                              : reader::tower_kind::bignum,
                                          10,
                                          {}};
                std::ranges::copy(spelling, tower.spelling.storage.begin());
                tower.spelling.length = static_cast<int>(spelling.size());
                return emit(st, leaf(tower));
            }
            if (auto const x = eval::detail::float_of(v)) {
                // A float goes back to source as the shortest spelling that
                // reads back as it.
                auto const spelling = eval::float_spelling(*x);
                reader::datum_tower tower{reader::tower_kind::floating, 10, {}};
                std::ranges::copy(spelling, tower.spelling.storage.begin());
                tower.spelling.length = static_cast<int>(spelling.size());
                return emit(st, leaf(tower));
            }
            if (auto const *c = std::get_if<eval::value_character>(&v))
                return emit(st, leaf(reader::datum_character{c->value}));
            if (auto const *s = std::get_if<eval::value_symbol>(&v)) {
                bool const keyword =
                    s->id.valid() && symbols.name(s->id).starts_with(':');
                return emit(st, keyword ? leaf(reader::datum_keyword{s->id})
                                        : leaf(reader::datum_symbol{s->id}));
            }
            if (auto const *text = std::get_if<eval::value_string>(&v)) {
                auto const chars = store.string(text->ref);
                if (std::ssize(chars) > reader::max_string_chars) {
                    st.failure = foundation::parse_error{
                        {}, "macro expansion string too long"};
                    return foundation::step_status::done;
                }
                reader::datum_string copy{};
                std::ranges::copy(chars, copy.storage.begin());
                copy.length = static_cast<int>(chars.size());
                return emit(st, leaf(copy));
            }
            auto const *vector = std::get_if<eval::value_vector>(&v);
            if (!std::holds_alternative<eval::value_cons>(v) &&
                vector == nullptr) {
                st.failure = foundation::parse_error{
                    {}, "macro expansion object has no source syntax"};
                return foundation::step_status::done;
            }
            // A vector is rebuilt from its list of elements, which is
            // always proper.
            auto const parts = detail::split_chain<max_list>(
                vector != nullptr ? store.vector_contents(*vector) : v, store);
            if (parts.elements.size() > max_list) {
                st.failure = foundation::parse_error{
                    {}, "macro expansion list too wide"};
                return foundation::step_status::done;
            }
            bool const dotted = !eval::is_false(parts.tail, known);
            int const pending =
                static_cast<int>(parts.elements.size()) + (dotted ? 2 : 1);
            if (st.work.size() + pending > st.work.capacity()) {
                st.failure = full;
                return foundation::step_status::done;
            }
            st.work.push_back(
                detail::reify_task{{},
                                   static_cast<int>(parts.elements.size()),
                                   dotted,
                                   true,
                                   vector != nullptr});
            if (dotted) {
                st.work.push_back(detail::reify_task{parts.tail});
            }
            st.work.append_range(
                parts.elements | std::views::reverse |
                std::views::transform([](eval::value const &element) {
                    return detail::reify_task{element};
                }));
            return foundation::step_status::running;
        });
    if (current.failure) {
        return *current.failure;
    }
    if (!finished.has_value()) {
        return full;
    }
    current.out.set_root(current.done[0]);
    return current.out;
}
// a65ae425-b6ed-487c-881f-28c295cbee74 end

#endif
