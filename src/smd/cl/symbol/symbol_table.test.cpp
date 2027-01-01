// src/smd/cl/symbol/symbol_table.test.cpp                         -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/symbol/symbol_table.hpp>
#include <smd/cl/symbol/symbol_table.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <string_view>

namespace {

// Three deliberately distinct slot types, so a slot written into the wrong
// slot would fail to compile rather than silently pass.
struct value_slot {
    int payload{};
    friend constexpr auto operator==(value_slot, value_slot) -> bool = default;
};

struct function_slot {
    int payload{};
    friend constexpr auto operator==(function_slot, function_slot)
        -> bool = default;
};

struct macro_slot {
    int payload{};
    friend constexpr auto operator==(macro_slot, macro_slot) -> bool = default;
};

using table =
    smd::cl::symbol::symbol_table<value_slot, function_slot, macro_slot, 8, 64>;

} // namespace

TEST_CASE("SymbolTableTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("SymbolTableTest - EmptyTable") {
    table const t;
    CHECK(t.size() == 0);
    CHECK(t.capacity() == 8);
    CHECK(t.name_chars_used() == 0);
    CHECK(t.name_chars_capacity() == 64);
    CHECK(!t.find("nil").has_value());
}

TEST_CASE("SymbolTableTest - InterningTwiceYieldsSameId") {
    table t;
    auto const a = t.intern("cons");
    auto const b = t.intern("cons");
    CHECK(a == b);
    CHECK(t.size() == 1);
    CHECK(t.name_chars_used() == 4);
}

TEST_CASE("SymbolTableTest - DistinctNamesYieldDistinctIds") {
    table t;
    auto const a = t.intern("car");
    auto const b = t.intern("cdr");
    CHECK(a != b);
    CHECK(t.size() == 2);
}

TEST_CASE("SymbolTableTest - FindReturnsTheInternedId") {
    table t;
    auto const a = t.intern("lambda");
    auto const found = t.find("lambda");
    REQUIRE(found.has_value());
    CHECK(*found == a);
    CHECK(!t.find("lambd").has_value());
}

TEST_CASE("SymbolTableTest - NameRecoversTheInternedSpelling") {
    table t;
    auto const a = t.intern("quote");
    CHECK(t.name(a) == "quote");
    CHECK(t.is_interned(a));
}

TEST_CASE("SymbolTableTest - NamesAreCopiedNotViewed") {
    // D12's self-containedness: the table owns its characters, so mutating
    // the caller's buffer after interning must not change the symbol's name.
    std::array<char, 3> buf{'f', 'o', 'o'};
    table t;
    auto const id = t.intern(std::string_view{buf.data(), buf.size()});
    buf[0] = 'z';
    CHECK(t.name(id) == "foo");
}

TEST_CASE("SymbolTableTest - UninternedSymbolIsNeverFoundByName") {
    table t;
    auto const g = t.make_uninterned("g1");
    CHECK(!t.find("g1").has_value());
    CHECK(t.name(g) == "g1");
    CHECK(!t.is_interned(g));

    // Interning the same spelling afterwards yields a different symbol.
    auto const i = t.intern("g1");
    CHECK(i != g);
    REQUIRE(t.find("g1").has_value());
    CHECK(*t.find("g1") == i);

    // Two uninterned symbols with the same name are distinct.
    CHECK(t.make_uninterned("g1") != g);
}

namespace {

// Names chosen to cross every case of the name order: two lengths, names
// of one length that differ in their last character, a name that is a
// prefix of another, and an order of interning that is not the name order.
constexpr std::array<std::string_view, 6> out_of_order_names{
    "list", "car", "cdr", "cons", "ca", "caar"};

constexpr auto every_name_is_found_with_its_own_id() -> bool {
    table t;
    std::array<smd::cl::symbol::symbol_id, 6> ids{};
    std::ranges::transform(
        out_of_order_names, ids.begin(),
        [&t](std::string_view name) { return t.intern(name); });
    return std::ranges::equal(
        out_of_order_names, ids, {},
        [&t](std::string_view name) { return t.find(name); },
        [](smd::cl::symbol::symbol_id id) { return std::optional{id}; });
}

constexpr auto a_missing_name_is_not_found_wherever_it_would_stand() -> bool {
    table t;
    std::ranges::for_each(out_of_order_names,
                          [&t](std::string_view name) { t.intern(name); });
    // Before every name, between two lengths, between two names of one
    // length, a prefix of a name, a name extended, and after every name.
    return std::ranges::none_of(
        std::array<std::string_view, 6>{"a", "cb", "cbr", "con", "consp",
                                        "zzzzz"},
        [&t](std::string_view name) { return t.find(name).has_value(); });
}

constexpr auto interning_again_in_another_order_adds_nothing() -> bool {
    table t;
    std::ranges::for_each(out_of_order_names,
                          [&t](std::string_view name) { t.intern(name); });
    auto const size = t.size();
    return std::ranges::all_of(out_of_order_names | std::views::reverse,
                               [&t](std::string_view name) {
                                   return t.intern(name) == *t.find(name);
                               }) &&
           t.size() == size;
}

constexpr auto an_uninterned_name_takes_no_place_in_the_order() -> bool {
    table t;
    auto const car = t.intern("car");
    auto const fresh = t.make_uninterned("cdr");
    auto const cons = t.intern("cons");
    auto const cdr = t.intern("cdr");
    return cdr != fresh && t.find("cdr") == cdr && t.find("car") == car &&
           t.find("cons") == cons && !t.is_interned(fresh);
}

} // namespace

static_assert(every_name_is_found_with_its_own_id());
static_assert(a_missing_name_is_not_found_wherever_it_would_stand());
static_assert(interning_again_in_another_order_adds_nothing());
static_assert(an_uninterned_name_takes_no_place_in_the_order());

TEST_CASE("SymbolTableTest - LookupDoesNotDependOnInterningOrder") {
    CHECK(every_name_is_found_with_its_own_id());
    CHECK(a_missing_name_is_not_found_wherever_it_would_stand());
    CHECK(interning_again_in_another_order_adds_nothing());
    CHECK(an_uninterned_name_takes_no_place_in_the_order());
}

TEST_CASE("SymbolTableTest - SlotsStartUnbound") {
    table t;
    auto const a = t.intern("x");
    CHECK(!t.value(a).has_value());
    CHECK(!t.function(a).has_value());
    CHECK(!t.macro(a).has_value());
}

TEST_CASE("SymbolTableTest - SlotsAreIndependentlyWritable") {
    table t;
    auto const a = t.intern("x");
    auto const b = t.intern("y");

    t.set_value(a, value_slot{1});
    CHECK(t.value(a) == std::optional{value_slot{1}});
    CHECK(!t.function(a).has_value());
    CHECK(!t.macro(a).has_value());
    CHECK(!t.value(b).has_value());

    t.set_function(a, function_slot{2});
    t.set_macro(a, macro_slot{3});
    CHECK(t.value(a) == std::optional{value_slot{1}});
    CHECK(t.function(a) == std::optional{function_slot{2}});
    CHECK(t.macro(a) == std::optional{macro_slot{3}});

    // Overwriting one slot leaves the others alone.
    t.set_value(a, value_slot{4});
    CHECK(t.value(a) == std::optional{value_slot{4}});
    CHECK(t.function(a) == std::optional{function_slot{2}});
    CHECK(t.macro(a) == std::optional{macro_slot{3}});
}

// Compile-time twins: interning, identity, lookup, self-containment, and the
// slots are all part of the constexpr contract.

static_assert([] {
    table t;
    return t.intern("cons") == t.intern("cons");
}());

static_assert([] {
    table t;
    return t.intern("car") != t.intern("cdr");
}());

static_assert([] {
    table t;
    auto const a = t.intern("lambda");
    return t.find("lambda") == std::optional{a} && !t.find("lambd").has_value();
}());

static_assert([] {
    std::array<char, 3> buf{'f', 'o', 'o'};
    table t;
    auto const id = t.intern(std::string_view{buf.data(), buf.size()});
    buf[0] = 'z';
    return t.name(id) == std::string_view{"foo"};
}());

static_assert([] {
    table t;
    auto const g = t.make_uninterned("g1");
    return !t.find("g1").has_value() && t.name(g) == std::string_view{"g1"} &&
           !t.is_interned(g) && t.intern("g1") != g;
}());

static_assert([] {
    table t;
    auto const a = t.intern("x");
    if (t.value(a).has_value() || t.function(a).has_value() ||
        t.macro(a).has_value()) {
        return false;
    }
    t.set_value(a, value_slot{1});
    t.set_function(a, function_slot{2});
    t.set_macro(a, macro_slot{3});
    return t.value(a) == std::optional{value_slot{1}} &&
           t.function(a) == std::optional{function_slot{2}} &&
           t.macro(a) == std::optional{macro_slot{3}};
}());

// ------------------------------------------------------------------
// intern_checked: the same operation, diagnosing instead of asserting
// ------------------------------------------------------------------

namespace {

// A table with room for exactly two short names.
using tiny =
    smd::cl::symbol::symbol_table<value_slot, function_slot, macro_slot, 2, 4>;

// Interning a name the table already holds needs no capacity, so it succeeds
// even when the table is full — which is what makes the checked form usable
// on every symbol a form mentions rather than only on new ones.
constexpr auto rejects_only_what_needs_room() -> bool {
    tiny t;
    auto const first = smd::cl::symbol::intern_checked(t, "ab");
    auto const second = smd::cl::symbol::intern_checked(t, "cd");
    auto const again = smd::cl::symbol::intern_checked(t, "ab");
    auto const third = smd::cl::symbol::intern_checked(t, "ef");
    return first.has_value() && second.has_value() && again.has_value() &&
           again.value() == first.value() && !third.has_value();
}

// The two capacities are separate, and each is diagnosed on its own.
constexpr auto a_full_name_pool_is_diagnosed() -> bool {
    tiny t;
    return !smd::cl::symbol::intern_checked(t, "abcde").has_value();
}

// The position it was given travels with the diagnosis, so a reader-level
// failure keeps its place in the source.
constexpr auto the_position_survives() -> bool {
    tiny t;
    auto const where = smd::cl::foundation::source_pos{7, 1, 8};
    auto const failed = smd::cl::symbol::intern_checked(t, "abcde", where);
    return !failed.has_value() && failed.error().where == where;
}

} // namespace

static_assert(rejects_only_what_needs_room());
static_assert(a_full_name_pool_is_diagnosed());
static_assert(the_position_survives());

TEST_CASE("SymbolTableTest - InternCheckedDiagnosesCapacity") {
    CHECK(rejects_only_what_needs_room());
    CHECK(a_full_name_pool_is_diagnosed());
    CHECK(the_position_survives());
}

namespace {
constexpr auto special_metadata_is_independent_of_boundness() -> bool {
    table symbols;
    auto const x = symbols.intern("X");
    if (symbols.is_special(x) || symbols.value(x)) {
        return false;
    }
    symbols.proclaim_special(x);
    if (!symbols.is_special(x) || symbols.value(x)) {
        return false;
    }
    symbols.set_value(x, value_slot{3});
    symbols.set_function(x, function_slot{4});
    symbols.clear_value(x);
    return symbols.is_special(x) && !symbols.value(x) &&
           symbols.function(x) == function_slot{4};
}
} // namespace
static_assert(special_metadata_is_independent_of_boundness());
TEST_CASE("SymbolTableTest - SpecialMetadataAndUnboundness") {
    CHECK(special_metadata_is_independent_of_boundness());
}

namespace {
constexpr auto clearing_one_operator_slot_leaves_the_others() -> bool {
    table symbols;
    auto const m = symbols.intern("M");
    symbols.set_value(m, value_slot{1});
    symbols.set_function(m, function_slot{2});
    symbols.set_macro(m, macro_slot{3});
    symbols.clear_function(m);
    if (symbols.function(m) || symbols.macro(m) != macro_slot{3}) {
        return false;
    }
    symbols.set_function(m, function_slot{4});
    symbols.clear_macro(m);
    return !symbols.macro(m) && symbols.function(m) == function_slot{4} &&
           symbols.value(m) == value_slot{1};
}
} // namespace
static_assert(clearing_one_operator_slot_leaves_the_others());
TEST_CASE("SymbolTableTest - ClearingOneOperatorSlotLeavesTheOthers") {
    CHECK(clearing_one_operator_slot_leaves_the_others());
}

namespace {
// The standard special variables `cl` gives a meaning to are special as
// soon as they are interned, with no value until the program gives one.
constexpr auto standard_specials_are_special_when_interned() -> bool {
    table symbols;
    auto const output = symbols.intern("*STANDARD-OUTPUT*");
    auto const base = symbols.intern("*PRINT-BASE*");
    auto const other = symbols.intern("*OUTPUT*");
    return smd::cl::symbol::is_standard_special("*STANDARD-OUTPUT*") &&
           !smd::cl::symbol::is_standard_special("*STANDARD-INPUT*") &&
           symbols.is_special(output) && symbols.is_special(base) &&
           !symbols.is_special(other) && !symbols.value(output);
}
} // namespace
static_assert(standard_specials_are_special_when_interned());
TEST_CASE("SymbolTableTest - StandardSpecials") {
    CHECK(standard_specials_are_special_when_interned());
}
