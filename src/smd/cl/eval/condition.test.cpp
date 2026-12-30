// src/smd/cl/eval/condition.test.cpp                             -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/condition.hpp>
#include <smd/cl/eval/condition.hpp> // test 2nd include OK

#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <ranges>
#include <string_view>
#include <variant>

using smd::cl::eval::condition_slot;
using smd::cl::eval::condition_type;
using smd::cl::eval::condition_type_entry;
using smd::cl::eval::condition_types;
using smd::cl::eval::heap;
using smd::cl::eval::is_subtype;
using smd::cl::eval::standard_symbols;
using smd::cl::eval::symbol_value;
using smd::cl::eval::value;
using smd::cl::eval::value_condition;
using smd::cl::eval::value_fixnum;

namespace {

using table_type = smd::cl::symbol::symbol_table<int, int, int, 32, 256>;
using store_type = heap<16, 16, 1>;

/// A table holding NIL, T and the names the tests below use.
struct fixture {
    table_type symbols{};
    store_type store{};
    standard_symbols known{};

    constexpr fixture() {
        known = standard_symbols{symbols.intern("NIL"), symbols.intern("T")};
    }

    constexpr auto symbol(std::string_view name) -> value {
        return symbol_value(symbols.intern(name));
    }
};

// ------------------------------------------------------------------
// The type table
// ------------------------------------------------------------------

// The table is indexed by the enumeration it describes.
constexpr auto the_table_is_in_enumeration_order() -> bool {
    return std::ranges::all_of(
        std::views::iota(0, smd::cl::eval::condition_type_count),
        [](int index) {
            return static_cast<int>(condition_types[index].type) == index;
        });
}

// Every type is a subtype of itself and of CONDITION, and the supertype sets
// are closed: a supertype's supertypes are the type's too.
constexpr auto supertypes_are_reflexive_and_closed() -> bool {
    return std::ranges::all_of(
        condition_types, [](condition_type_entry const &entry) {
            auto const of_super = [&](condition_type_entry const &super) {
                return !is_subtype(entry.type, super.type) ||
                       (entry.supertypes & super.supertypes) ==
                           super.supertypes;
            };
            return is_subtype(entry.type, entry.type) &&
                   is_subtype(entry.type, condition_type::condition) &&
                   std::ranges::all_of(condition_types, of_super);
        });
}

// The two branches of the graph stay apart.
constexpr auto warnings_are_not_errors() -> bool {
    return !is_subtype(condition_type::simple_warning, condition_type::error) &&
           !is_subtype(condition_type::type_error, condition_type::warning) &&
           is_subtype(condition_type::simple_error,
                      condition_type::simple_condition) &&
           is_subtype(condition_type::undefined_function,
                      condition_type::cell_error);
}

// DIVISION-BY-ZERO is an ARITHMETIC-ERROR, which is an ERROR and not a
// TYPE-ERROR, and the two slots belong to ARITHMETIC-ERROR.
constexpr auto division_by_zero_is_an_arithmetic_error() -> bool {
    using smd::cl::eval::condition_slot;
    using smd::cl::eval::condition_slots;
    auto const owner = [](condition_slot slot) {
        return condition_slots[static_cast<int>(slot)].owner;
    };
    return is_subtype(condition_type::division_by_zero,
                      condition_type::arithmetic_error) &&
           is_subtype(condition_type::arithmetic_error,
                      condition_type::error) &&
           !is_subtype(condition_type::arithmetic_error,
                       condition_type::type_error) &&
           !is_subtype(condition_type::arithmetic_error,
                       condition_type::division_by_zero) &&
           owner(condition_slot::operation) ==
               condition_type::arithmetic_error &&
           owner(condition_slot::operands) == condition_type::arithmetic_error;
}

// ------------------------------------------------------------------
// Names
// ------------------------------------------------------------------

// A name is a condition type only when it is the interned symbol so named.
constexpr auto only_the_interned_name_is_a_type() -> bool {
    fixture f;
    auto const interned = f.symbol("TYPE-ERROR");
    auto const lookalike =
        symbol_value(f.symbols.make_uninterned("TYPE-ERROR"));
    auto const other = f.symbol("CAR");
    return smd::cl::eval::condition_type_of(interned, f.symbols) ==
               condition_type::type_error &&
           !smd::cl::eval::condition_type_of(lookalike, f.symbols) &&
           !smd::cl::eval::condition_type_of(other, f.symbols) &&
           !smd::cl::eval::condition_type_of(value{value_fixnum{1}}, f.symbols);
}

// ------------------------------------------------------------------
// Making conditions
// ------------------------------------------------------------------

// MAKE-CONDITION fills the slots the type has, from their keywords.
constexpr auto make_condition_fills_slots() -> bool {
    fixture f;
    std::array const args{f.symbol("TYPE-ERROR"), f.symbol(":DATUM"),
                          value{value_fixnum{7}}, f.symbol(":EXPECTED-TYPE"),
                          f.symbol("LIST")};
    auto const made =
        smd::cl::eval::make_condition(f.store, args, f.known, f.symbols);
    if (!made.has_value()) {
        return false;
    }
    auto const datum = smd::cl::eval::read_condition_slot(
        f.store, made.value(), condition_slot::datum);
    auto const expected = smd::cl::eval::read_condition_slot(
        f.store, made.value(), condition_slot::expected_type);
    auto const name = smd::cl::eval::read_condition_slot(f.store, made.value(),
                                                         condition_slot::name);
    return datum == value{value_fixnum{7}} && expected == f.symbol("LIST") &&
           !name;
}

// A keyword for a slot the type does not have is diagnosed, as is a type
// name that is not a condition type.
constexpr auto make_condition_rejects_what_it_cannot_make() -> bool {
    fixture f;
    std::array const foreign{f.symbol("CONTROL-ERROR"), f.symbol(":DATUM"),
                             value{value_fixnum{1}}};
    std::array const odd{f.symbol("TYPE-ERROR"), f.symbol(":DATUM")};
    std::array const unknown{f.symbol("CAR")};
    return !smd::cl::eval::make_condition(f.store, foreign, f.known, f.symbols)
                .has_value() &&
           !smd::cl::eval::make_condition(f.store, odd, f.known, f.symbols)
                .has_value() &&
           !smd::cl::eval::make_condition(f.store, unknown, f.known, f.symbols)
                .has_value();
}

// Two conditions made alike are distinct objects.
constexpr auto conditions_have_identity() -> bool {
    fixture f;
    std::array const args{f.symbol("CONTROL-ERROR")};
    auto const first =
        smd::cl::eval::make_condition(f.store, args, f.known, f.symbols);
    auto const second =
        smd::cl::eval::make_condition(f.store, args, f.known, f.symbols);
    return first.has_value() && second.has_value() &&
           first.value() != second.value();
}

// A string designates a simple condition of the operator's own type, with the
// remaining arguments as its format arguments.
constexpr auto a_string_designates_a_simple_condition() -> bool {
    fixture f;
    auto const control = f.store.make_string("x");
    if (!control.has_value()) {
        return false;
    }
    std::array const args{control.value(), value{value_fixnum{1}},
                          value{value_fixnum{2}}};
    auto const made = smd::cl::eval::coerce_condition(
        f.store, args, condition_type::simple_warning, f.known, f.symbols);
    if (!made.has_value()) {
        return false;
    }
    auto const arguments = smd::cl::eval::read_condition_slot(
        f.store, made.value(), condition_slot::format_arguments);
    return std::get<value_condition>(made.value()).type ==
               condition_type::simple_warning &&
           arguments && std::ranges::distance(f.store.list(*arguments)) == 2;
}

// ------------------------------------------------------------------
// TYPEP
// ------------------------------------------------------------------

constexpr auto typep_follows_the_supertypes() -> bool {
    fixture f;
    std::array const args{f.symbol("UNBOUND-VARIABLE")};
    auto const made =
        smd::cl::eval::make_condition(f.store, args, f.known, f.symbols);
    auto const is = [&](value const &object, std::string_view type) {
        auto const answer = smd::cl::eval::condition_typep(
            object, f.symbol(type), f.known, f.symbols);
        return answer.has_value() && answer.value();
    };
    return made.has_value() && is(made.value(), "CELL-ERROR") &&
           is(made.value(), "ERROR") && !is(made.value(), "WARNING") &&
           !is(value{value_fixnum{1}}, "CONDITION") &&
           smd::cl::eval::condition_typep(made.value(), symbol_value(f.known.t),
                                          f.known, f.symbols)
               .value() &&
           !smd::cl::eval::condition_typep(made.value(), f.symbol("CAR"),
                                           f.known, f.symbols)
                .has_value();
}

} // namespace

static_assert(the_table_is_in_enumeration_order());
static_assert(supertypes_are_reflexive_and_closed());
static_assert(warnings_are_not_errors());
static_assert(division_by_zero_is_an_arithmetic_error());
static_assert(only_the_interned_name_is_a_type());
static_assert(make_condition_fills_slots());
static_assert(make_condition_rejects_what_it_cannot_make());
static_assert(conditions_have_identity());
static_assert(a_string_designates_a_simple_condition());
static_assert(typep_follows_the_supertypes());

TEST_CASE("ConditionTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("ConditionTest - TypeTable") {
    CHECK(the_table_is_in_enumeration_order());
    CHECK(supertypes_are_reflexive_and_closed());
    CHECK(warnings_are_not_errors());
    CHECK(division_by_zero_is_an_arithmetic_error());
}

TEST_CASE("ConditionTest - Names") {
    CHECK(only_the_interned_name_is_a_type());
}

TEST_CASE("ConditionTest - MakingConditions") {
    CHECK(make_condition_fills_slots());
    CHECK(make_condition_rejects_what_it_cannot_make());
    CHECK(conditions_have_identity());
    CHECK(a_string_designates_a_simple_condition());
}

TEST_CASE("ConditionTest - Typep") { CHECK(typep_follows_the_supertypes()); }
