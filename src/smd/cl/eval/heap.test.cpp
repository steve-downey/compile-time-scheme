// src/smd/cl/eval/heap.test.cpp                                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/heap.hpp> // test 2nd include OK

#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/symbol/symbol_id.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <iterator>
#include <ranges>
#include <string_view>
#include <variant>

using smd::cl::eval::as_cons;
using smd::cl::eval::bignum_digit;
using smd::cl::eval::closure_ref;
using smd::cl::eval::cons_ref;
using smd::cl::eval::growing_heap;
using smd::cl::eval::heap;
using smd::cl::eval::standard_symbols;
using smd::cl::eval::value;
using smd::cl::eval::value_bignum;
using smd::cl::eval::value_fixnum;
using smd::cl::eval::value_string;
using smd::cl::eval::value_symbol;
using smd::cl::eval::value_vector;
using smd::cl::foundation::result;
using smd::cl::symbol::symbol_id;

namespace {

using store_type = heap<16, 16, 4>;

constexpr standard_symbols known{symbol_id{0}, symbol_id{1}};

constexpr auto nil() -> value { return smd::cl::eval::nil_value(known); }

constexpr auto number(int n) -> value { return value{value_fixnum{n}}; }

// ------------------------------------------------------------------
// list_view's contract: order, termination, emptiness
// ------------------------------------------------------------------

// The range instance's documented order is car first, then the cdr chain.
static_assert(std::ranges::forward_range<store_type::list_view>);
static_assert(std::ranges::view<store_type::list_view>);

// Builds (1 2 3) and reads it back through list_view.
constexpr auto list_view_yields_elements_in_order() -> bool {
    store_type store;
    auto tail = store.cons(number(3), nil());
    auto middle = store.cons(number(2), tail.value());
    auto head = store.cons(number(1), middle.value());
    int seen = 0;
    int product = 1;
    std::ranges::for_each(store.list(head.value()), [&](value const &v) {
        ++seen;
        product *= 10;
        product += std::get<value_fixnum>(v).value;
    });
    return seen == 3 && product == 1123;
}

// The empty list has no elements, and that falls out of the representation
// rather than being a special case: `nil` is not a cons, so the range is
// empty for the same reason a fixnum's is.
constexpr auto a_non_cons_is_an_empty_range() -> bool {
    store_type store;
    return std::ranges::distance(store.list(nil())) == 0 &&
           std::ranges::distance(store.list(number(7))) == 0 &&
           std::ranges::empty(store.list(nil()));
}

// Iteration stops at the first non-cons tail, so a dotted list yields its
// elements and drops its tail. Documented behaviour, pinned.
constexpr auto a_dotted_list_drops_its_tail() -> bool {
    store_type store;
    auto const dotted = store.cons(number(1), number(2));
    return std::ranges::distance(store.list(dotted.value())) == 1;
}

// ------------------------------------------------------------------
// Allocation
// ------------------------------------------------------------------

constexpr auto cons_returns_a_handle_to_what_it_stored() -> bool {
    store_type store;
    auto const pair = store.cons(number(4), number(5));
    if (!pair.has_value()) {
        return false;
    }
    cons_ref const ref = as_cons(pair.value());
    return ref.valid() && store.cell(ref).car == number(4) &&
           store.cell(ref).cdr == number(5) && !as_cons(number(4)).valid();
}

constexpr auto strings_own_their_characters() -> bool {
    store_type store;
    auto const first = store.make_string("ab");
    auto const second = store.make_string("cde");
    if (!first.has_value() || !second.has_value()) {
        return false;
    }
    return store.string(std::get<value_string>(first.value()).ref) == "ab" &&
           store.string(std::get<value_string>(second.value()).ref) == "cde";
}

// Any run of characters makes a string, such as a view that converts the
// characters it reads.
constexpr auto a_range_of_characters_makes_a_string() -> bool {
    store_type store;
    auto const made = store.make_string(
        std::views::repeat('z', 3) |
        std::views::transform([](char c) { return static_cast<char>(c - 1); }));
    return made.has_value() &&
           store.string(std::get<value_string>(made.value()).ref) == "yyy";
}

// A range whose length is not known until it is walked, as a list's is not,
// makes a string of just the characters it yields.
constexpr auto an_unmeasured_range_makes_a_string() -> bool {
    store_type store;
    std::string_view const text = "abc123";
    auto const made = store.make_string(
        text | std::views::take_while([](char c) { return c >= 'a'; }));
    return made.has_value() &&
           store.string(std::get<value_string>(made.value()).ref) == "abc";
}

// A string's identity is its place in the pool, so two empty strings made
// one after the other must not share a place.
constexpr auto empty_strings_are_distinct() -> bool {
    store_type store;
    auto const first = store.make_string("");
    auto const second = store.make_string("");
    if (!first.has_value() || !second.has_value()) {
        return false;
    }
    return first.value() != second.value() &&
           store.string(std::get<value_string>(first.value()).ref).empty();
}

// A vector takes the list it is given as its own, and its header cell gives
// it an identity, so two empty vectors are distinct.
constexpr auto a_vector_holds_its_list_and_length() -> bool {
    store_type store;
    auto const nil = value{value_symbol{}};
    auto const tail = store.cons(value{value_fixnum{2}}, nil);
    auto const list = store.cons(value{value_fixnum{1}}, tail.value());
    auto const made = store.make_vector(list.value());
    auto const empty = store.make_vector(nil);
    auto const other = store.make_vector(nil);
    if (!made.has_value() || !empty.has_value() || !other.has_value()) {
        return false;
    }
    auto const vector = std::get<value_vector>(made.value());
    return store.vector_length(vector) == 2 &&
           store.vector_contents(vector) == list.value() &&
           store.vector_length(std::get<value_vector>(empty.value())) == 0 &&
           empty.value() != other.value();
}

// A store replaces one character of one string: another string with the
// same characters keeps its own, and the string keeps its length.
constexpr auto a_store_changes_one_string() -> bool {
    store_type store;
    auto const first = store.make_string("abc");
    auto const second = store.make_string("abc");
    if (!first.has_value() || !second.has_value()) {
        return false;
    }
    auto const changed = std::get<value_string>(first.value()).ref;
    store.set_char(changed, 1, 'z');
    return store.string(changed) == "azc" &&
           store.string(std::get<value_string>(second.value()).ref) == "abc";
}

// A string's characters change through the span it gives, and only that
// string's; a vector given a new list of elements keeps its identity.
constexpr auto sequences_change_through_the_heap() -> bool {
    store_type store;
    auto const first = store.make_string("abc");
    auto const second = store.make_string("abc");
    auto const tail = store.cons(number(2), nil());
    if (!first.has_value() || !second.has_value() || !tail.has_value()) {
        return false;
    }
    auto const changed = std::get<value_string>(first.value()).ref;
    std::ranges::reverse(store.characters(changed));
    auto const elements = store.cons(number(1), tail.value());
    auto const made = store.make_vector(elements.value());
    auto const other = store.cons(number(3), nil());
    if (!made.has_value() || !other.has_value()) {
        return false;
    }
    auto const vector = std::get<value_vector>(made.value());
    auto const replacement = store.cons(number(4), other.value());
    store.set_vector_contents(vector, replacement.value());
    return store.string(changed) == "cba" &&
           store.string(std::get<value_string>(second.value()).ref) == "abc" &&
           store.characters(changed).size() == 3 &&
           store.vector_contents(vector) == replacement.value() &&
           store.vector_length(vector) == 2;
}

constexpr auto closures_remember_node_and_environment() -> bool {
    store_type store;
    auto const made = store.make_closure(9, number(3));
    return made.has_value() && made.value().valid() &&
           store.closure_at(made.value()).lambda_node == 9 &&
           store.closure_at(made.value()).env == number(3);
}

// ------------------------------------------------------------------
// Capacity is diagnosed, never asserted
// ------------------------------------------------------------------

// A program merely too big for its arena gets an error, not an assert and
// not a truncated answer. The discipline the elaborator's add_leaf_checked
// established, carried into the evaluator.
constexpr auto a_full_heap_is_diagnosed() -> bool {
    heap<1, 1, 1> store;
    return store.cons(nil(), nil()).has_value() &&
           !store.cons(nil(), nil()).has_value();
}

constexpr auto a_full_string_pool_is_diagnosed() -> bool {
    heap<1, 3, 1> store;
    heap<1, 3, 1> empties;
    return store.make_string("abc").has_value() &&
           !store.make_string("d").has_value() &&
           !heap<1, 3, 1>{}.make_string("abcd").has_value() &&
           empties.make_string("").has_value() &&
           empties.make_string("ab").has_value() &&
           !empties.make_string("").has_value();
}

constexpr auto too_many_closures_is_diagnosed() -> bool {
    heap<1, 1, 1> store;
    return store.make_closure(0, nil()).has_value() &&
           !store.make_closure(1, nil()).has_value();
}

// ------------------------------------------------------------------
// A heap that grows
// ------------------------------------------------------------------

// The pools' first blocks hold 1024 elements each. Five thousand cells are
// made without a diagnosis, and the first one is where it was.
constexpr auto a_growing_heap_is_not_full() -> bool {
    growing_heap store;
    auto const first = store.cons(number(0), nil());
    auto const &held = store.cell(as_cons(first.value()));
    auto const all =
        std::ranges::all_of(std::views::iota(1, 5000), [&store](int n) {
            return store.cons(number(n), nil()).has_value();
        });
    return all && held.car == number(0) &&
           &store.cell(as_cons(first.value())) == &held;
}

// Four hundred strings of eight characters pass two block edges, where a
// string that does not fit starts the next block. Each is whole, and a
// view of the first string is still good at the end.
constexpr auto a_growing_heap_keeps_a_string_whole() -> bool {
    growing_heap store;
    auto const first = store.make_string("first");
    auto const view = store.string(std::get<value_string>(first.value()).ref);
    auto const all =
        std::ranges::all_of(std::views::iota(0, 400), [&store](int) {
            auto const made = store.make_string("abcdefgh");
            return made.has_value() &&
                   store.string(std::get<value_string>(made.value()).ref) ==
                       "abcdefgh";
        });
    return all && view == "first";
}

// A string longer than the first blocks goes in the first block that
// holds it.
constexpr auto a_growing_heap_holds_a_long_string() -> bool {
    growing_heap store;
    auto const made = store.make_string(std::views::repeat('x', 3000));
    if (!made.has_value()) {
        return false;
    }
    auto const text = store.string(std::get<value_string>(made.value()).ref);
    return text.size() == 3000 &&
           std::ranges::all_of(text, [](char c) { return c == 'x'; });
}

// Seventy bignums of sixteen digits pass a block edge, where one that
// does not fit starts the next block. Each reads back, and the first one
// made is found again under the handle it had.
constexpr auto a_growing_heap_interns_bignums() -> bool {
    growing_heap store;
    std::array<bignum_digit, 2> const one{1, 1};
    auto const first = store.make_bignum(false, one);
    auto const all = std::ranges::all_of(std::views::iota(2, 72), [&store](
                                                                      int n) {
        std::array<bignum_digit, 16> digits{};
        digits.fill(static_cast<bignum_digit>(n));
        auto const made = store.make_bignum(false, digits);
        return made.has_value() &&
               std::ranges::equal(store.bignum_digits(
                                      std::get<value_bignum>(made.value()).ref),
                                  digits);
    });
    auto const again = store.make_bignum(false, one);
    return all && first.has_value() && again.has_value() &&
           first.value() == again.value();
}

// A growing heap made from a fixed one holds each object under the handle
// the fixed one gave it, and then takes more than the fixed one could.
constexpr auto a_grown_heap_holds_what_the_fixed_one_held() -> bool {
    heap<2, 16, 1> fixed;
    auto const list = fixed.cons(number(1), nil());
    auto const pair = fixed.cons(number(2), list.value());
    auto const text = fixed.make_string("abc");
    auto const empty = fixed.make_string("");
    std::array<bignum_digit, 2> const digits{7, 9};
    auto const big = fixed.make_bignum(true, digits);
    auto const made = fixed.make_closure(3, list.value());
    if (fixed.cons(number(3), nil()).has_value()) {
        return false;
    }
    growing_heap grown{fixed};
    auto const more = grown.cons(number(3), pair.value());
    return more.has_value() &&
           std::ranges::equal(grown.list(more.value()),
                              std::array{number(3), number(2), number(1)}) &&
           grown.string(std::get<value_string>(text.value()).ref) == "abc" &&
           grown.string(std::get<value_string>(empty.value()).ref).empty() &&
           std::ranges::equal(
               grown.bignum_digits(std::get<value_bignum>(big.value()).ref),
               digits) &&
           grown.make_bignum(true, digits).value() == big.value() &&
           grown.closure_at(made.value()).lambda_node == 3;
}

} // namespace

static_assert(list_view_yields_elements_in_order());
static_assert(a_non_cons_is_an_empty_range());
static_assert(a_dotted_list_drops_its_tail());
static_assert(cons_returns_a_handle_to_what_it_stored());
static_assert(strings_own_their_characters());
static_assert(a_range_of_characters_makes_a_string());
static_assert(an_unmeasured_range_makes_a_string());
static_assert(empty_strings_are_distinct());
static_assert(a_vector_holds_its_list_and_length());
static_assert(a_store_changes_one_string());
static_assert(sequences_change_through_the_heap());
static_assert(closures_remember_node_and_environment());
static_assert(a_full_heap_is_diagnosed());
static_assert(a_full_string_pool_is_diagnosed());
static_assert(too_many_closures_is_diagnosed());
static_assert(a_growing_heap_is_not_full());
static_assert(a_growing_heap_keeps_a_string_whole());
static_assert(a_growing_heap_holds_a_long_string());
static_assert(a_growing_heap_interns_bignums());
static_assert(a_grown_heap_holds_what_the_fixed_one_held());

TEST_CASE("HeapTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("HeapTest - ListViewContract") {
    CHECK(list_view_yields_elements_in_order());
    CHECK(a_non_cons_is_an_empty_range());
    CHECK(a_dotted_list_drops_its_tail());
}

TEST_CASE("HeapTest - Allocation") {
    CHECK(cons_returns_a_handle_to_what_it_stored());
    CHECK(strings_own_their_characters());
    CHECK(a_range_of_characters_makes_a_string());
    CHECK(an_unmeasured_range_makes_a_string());
    CHECK(empty_strings_are_distinct());
    CHECK(a_vector_holds_its_list_and_length());
    CHECK(a_store_changes_one_string());
    CHECK(sequences_change_through_the_heap());
    CHECK(closures_remember_node_and_environment());
}

TEST_CASE("HeapTest - CapacityIsDiagnosed") {
    CHECK(a_full_heap_is_diagnosed());
    CHECK(a_full_string_pool_is_diagnosed());
    CHECK(too_many_closures_is_diagnosed());
}

TEST_CASE("HeapTest - AHeapThatGrows") {
    CHECK(a_growing_heap_is_not_full());
    CHECK(a_growing_heap_keeps_a_string_whole());
    CHECK(a_growing_heap_holds_a_long_string());
    CHECK(a_growing_heap_interns_bignums());
    CHECK(a_grown_heap_holds_what_the_fixed_one_held());
}
