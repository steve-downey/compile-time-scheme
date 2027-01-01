// src/smd/cl/eval/builtin.test.cpp                               -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/builtin.hpp> // test 2nd include OK

#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/symbol/symbol_id.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <ranges>
#include <string>
#include <string_view>
#include <variant>

using smd::cl::eval::apply_builtin;
using smd::cl::eval::builtin_entry;
using smd::cl::eval::builtin_op;
using smd::cl::eval::builtins;
using smd::cl::eval::condition_type;
using smd::cl::eval::function_binding;
using smd::cl::eval::heap;
using smd::cl::eval::install_builtins;
using smd::cl::eval::outcome;
using smd::cl::eval::standard_symbols;
using smd::cl::eval::symbol_table;
using smd::cl::eval::value;
using smd::cl::eval::value_bignum;
using smd::cl::eval::value_fixnum;
using smd::cl::eval::value_string;
using smd::cl::foundation::static_vector;
using smd::cl::symbol::symbol_id;

namespace {

using store_type = heap<64, 16, 2>;
using args_type = static_vector<value, 8>;
using table_type = symbol_table<384, 3072>;

constexpr standard_symbols known{symbol_id{0}, symbol_id{1}};

constexpr auto nil() -> value { return smd::cl::eval::nil_value(known); }
constexpr auto truth() -> value { return smd::cl::eval::symbol_value(known.t); }
constexpr auto number(int n) -> value { return value{value_fixnum{n}}; }

constexpr auto args_of(std::initializer_list<value> vs) -> args_type {
    args_type xs;
    std::ranges::for_each(vs, [&xs](value const &v) { xs.push_back(v); });
    return xs;
}

// Applies @p op to @p vs on a throwaway heap.
constexpr auto applied(builtin_op op, std::initializer_list<value> vs)
    -> outcome {
    store_type store;
    return apply_builtin(op, args_of(vs), store, known);
}

constexpr auto yields(builtin_op op, std::initializer_list<value> vs,
                      value const &expected) -> bool {
    auto const result = applied(op, vs);
    return result.is_value() && result.as_value() == expected;
}

constexpr auto fails(builtin_op op, std::initializer_list<value> vs) -> bool {
    return applied(op, vs).is_error();
}

// ------------------------------------------------------------------
// No builtin unwinds
// ------------------------------------------------------------------

// The third channel has no producer here, and that is a property worth
// pinning rather than assuming: nothing among the builtins is a
// control-transfer operator, so a builtin completes with a value or an
// error and never with an unwind in flight.
constexpr auto no_builtin_ever_unwinds() -> bool {
    return !applied(builtin_op::car, {nil()}).is_unwind() &&
           !applied(builtin_op::car, {number(1)}).is_unwind() &&
           !applied(builtin_op::add, {truth()}).is_unwind() &&
           !applied(builtin_op::cons, {}).is_unwind();
}

// ------------------------------------------------------------------
// Lists
// ------------------------------------------------------------------

// ANSI 14.1.2: (car nil) and (cdr nil) are nil, not errors.
constexpr auto car_and_cdr_of_nil_are_nil() -> bool {
    return yields(builtin_op::car, {nil()}, nil()) &&
           yields(builtin_op::cdr, {nil()}, nil());
}

constexpr auto cons_car_cdr_round_trip() -> bool {
    store_type store;
    auto const pair = apply_builtin(
        builtin_op::cons, args_of({number(1), number(2)}), store, known);
    if (!pair.is_value()) {
        return false;
    }
    auto const one = args_of({pair.as_value()});
    return apply_builtin(builtin_op::car, one, store, known).as_value() ==
               number(1) &&
           apply_builtin(builtin_op::cdr, one, store, known).as_value() ==
               number(2);
}

constexpr auto list_builds_a_proper_list() -> bool {
    store_type store;
    auto const built =
        apply_builtin(builtin_op::list,
                      args_of({number(1), number(2), number(3)}), store, known);
    if (!built.is_value()) {
        return false;
    }
    auto const one = args_of({built.as_value()});
    return apply_builtin(builtin_op::length, one, store, known).as_value() ==
               number(3) &&
           apply_builtin(builtin_op::car, one, store, known).as_value() ==
               number(1);
}

constexpr auto list_of_nothing_is_nil() -> bool {
    return yields(builtin_op::list, {}, nil());
}

constexpr auto car_of_a_non_list_is_diagnosed() -> bool {
    return fails(builtin_op::car, {number(1)}) &&
           fails(builtin_op::cdr, {truth()}) &&
           fails(builtin_op::length, {number(1)});
}

// ------------------------------------------------------------------
// Predicates
// ------------------------------------------------------------------

constexpr auto null_and_not_are_the_same_test() -> bool {
    return yields(builtin_op::null, {nil()}, truth()) &&
           yields(builtin_op::not_, {nil()}, truth()) &&
           yields(builtin_op::null, {number(0)}, nil()) &&
           yields(builtin_op::not_, {number(0)}, nil());
}

// `nil` is an atom and a symbol and the empty list, all at once.
constexpr auto nil_answers_to_three_predicates() -> bool {
    return yields(builtin_op::atom, {nil()}, truth()) &&
           yields(builtin_op::symbolp, {nil()}, truth()) &&
           yields(builtin_op::consp, {nil()}, nil()) &&
           yields(builtin_op::null, {nil()}, truth());
}

constexpr auto consp_and_atom_are_complementary() -> bool {
    store_type store;
    auto const pair =
        apply_builtin(builtin_op::cons, args_of({nil(), nil()}), store, known);
    auto const one = args_of({pair.as_value()});
    return apply_builtin(builtin_op::consp, one, store, known).as_value() ==
               truth() &&
           apply_builtin(builtin_op::atom, one, store, known).as_value() ==
               nil();
}

// Identity is real here — an id, a cell index — rather than the pivot's
// string comparison on a symbol name (DIV-0002), so eq on two distinct
// cells is false even when their contents agree.
constexpr auto eq_is_identity_not_structure() -> bool {
    store_type store;
    auto const first = apply_builtin(builtin_op::cons,
                                     args_of({number(1), nil()}), store, known);
    auto const second = apply_builtin(
        builtin_op::cons, args_of({number(1), nil()}), store, known);
    auto const two = args_of({first.as_value(), second.as_value()});
    auto const same = args_of({first.as_value(), first.as_value()});
    return apply_builtin(builtin_op::eq, two, store, known).as_value() ==
               nil() &&
           apply_builtin(builtin_op::eq, same, store, known).as_value() ==
               truth();
}

// ------------------------------------------------------------------
// Arithmetic
// ------------------------------------------------------------------

// The identities, which is why + of nothing is 0 and * of nothing is 1.
constexpr auto n_ary_arithmetic_has_identities() -> bool {
    return yields(builtin_op::add, {}, number(0)) &&
           yields(builtin_op::multiply, {}, number(1)) &&
           yields(builtin_op::add, {number(2), number(3), number(4)},
                  number(9)) &&
           yields(builtin_op::multiply, {number(2), number(3)}, number(6));
}

// One argument negates; more subtract left to right.
constexpr auto subtraction_negates_one_argument() -> bool {
    return yields(builtin_op::subtract, {number(5)}, number(-5)) &&
           yields(builtin_op::subtract, {number(10), number(3), number(2)},
                  number(5)) &&
           fails(builtin_op::subtract, {});
}

// The comparisons are n-ary in ANSI: no adjacent pair out of order.
constexpr auto comparisons_are_n_ary() -> bool {
    return yields(builtin_op::less, {number(1), number(2), number(3)},
                  truth()) &&
           yields(builtin_op::less, {number(1), number(3), number(2)}, nil()) &&
           yields(builtin_op::greater, {number(3), number(2), number(1)},
                  truth()) &&
           yields(builtin_op::numeric_equal, {number(2), number(2)}, truth()) &&
           yields(builtin_op::numeric_equal, {number(2), number(3)}, nil()) &&
           yields(builtin_op::less, {number(1)}, truth());
}

constexpr auto arithmetic_on_a_non_number_is_diagnosed() -> bool {
    return fails(builtin_op::add, {number(1), truth()}) &&
           fails(builtin_op::less, {nil()});
}

constexpr int largest = std::numeric_limits<int>::max();
constexpr int smallest = std::numeric_limits<int>::min();

// A result outside the fixnum range is a bignum, and one inside it is a
// fixnum, however it was computed: each operation gives the integer ANSI
// gives, past the range of `int` or back inside it.
constexpr auto results_past_the_fixnum_range_are_bignums() -> bool {
    store_type store;
    auto const run = [&store](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known);
    };
    auto const decimal = [&store](outcome const &result) -> std::string {
        if (!result.is_value()) {
            return "error";
        }
        return smd::cl::eval::detail::integer_of(result.as_value(), store)
            .decimal();
    };
    auto const past = run(builtin_op::add, {number(largest), number(1)});
    auto const square =
        run(builtin_op::multiply, {number(65536), number(65536)});
    return std::holds_alternative<value_bignum>(past.as_value()) &&
           decimal(past) == "2147483648" &&
           decimal(run(builtin_op::subtract, {number(smallest), number(1)})) ==
               "-2147483649" &&
           decimal(run(builtin_op::subtract, {number(smallest)})) ==
               "2147483648" &&
           decimal(square) == "4294967296" &&
           decimal(run(builtin_op::one_plus, {number(largest)})) ==
               "2147483648" &&
           decimal(run(builtin_op::one_minus, {number(smallest)})) ==
               "-2147483649" &&
           decimal(run(builtin_op::abs, {number(smallest)})) == "2147483648" &&
           decimal(run(builtin_op::floor, {number(smallest), number(-1)})) ==
               "2147483648" &&
           decimal(run(builtin_op::divide, {number(smallest), number(-1)})) ==
               "2147483648" &&
           yields(builtin_op::add, {number(largest), number(1), number(-1)},
                  number(largest)) &&
           run(builtin_op::subtract, {past.as_value(), number(1)}).as_value() ==
               number(largest) &&
           decimal(run(builtin_op::multiply,
                       {square.as_value(), square.as_value()})) ==
               "18446744073709551616";
}

// Equal bignums are one bignum: the heap gives every bignum with one value
// the same handle, so EQL, which compares values, compares handles.
constexpr auto equal_bignums_share_a_handle() -> bool {
    store_type store;
    auto const run = [&store](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known).as_value();
    };
    auto const sum = run(builtin_op::add, {number(largest), number(1)});
    auto const product =
        run(builtin_op::multiply, {number(2), number(1073741824)});
    auto const other = run(builtin_op::add, {number(largest), number(2)});
    // The negation is the smallest fixnum, so it is a fixnum.
    auto const negated = run(builtin_op::subtract, {sum});
    return sum == product && sum != other && negated == number(smallest) &&
           run(builtin_op::eql, {sum, product}) == truth() &&
           run(builtin_op::eql, {sum, other}) == nil() &&
           run(builtin_op::less, {negated, sum, other}) == truth();
}

// The four roundings, checked against their definitions over a grid of
// dividends and divisors of both signs. Every one satisfies
// number = quotient * divisor + remainder. FLOOR's remainder is zero or has
// the divisor's sign, CEILING's is zero or has the opposite sign, and
// TRUNCATE's is zero or has the dividend's. ROUND's is at most half the
// divisor, and exactly half only when the quotient is even.
constexpr auto integer_division_rounds_four_ways() -> bool {
    using smd::cl::eval::rounding;
    using smd::cl::eval::detail::divide_rounding;
    using smd::cl::eval::detail::magnitude;
    auto const sign = [](int n) { return (n > 0) - (n < 0); };
    auto const holds = [&](auto const &triple) {
        auto const [n, d, how_index] = triple;
        if (d == 0) {
            return !divide_rounding(static_cast<rounding>(how_index), n, d)
                        .has_value();
        }
        auto const how = static_cast<rounding>(how_index);
        auto const divided = divide_rounding(how, n, d);
        if (!divided.has_value()) {
            return false;
        }
        auto const [q, r] = divided.value();
        bool const whole =
            q * d + r == n && 2 * magnitude(r) <= 2 * magnitude(d);
        switch (how) {
        case rounding::floor:
            return whole && (r == 0 || sign(r) == sign(d));
        case rounding::ceiling:
            return whole && (r == 0 || sign(r) == -sign(d));
        case rounding::truncate:
            return whole && (r == 0 || sign(r) == sign(n));
        case rounding::round:
            return whole && (2 * magnitude(r) < magnitude(d) ||
                             (2 * magnitude(r) == magnitude(d) && q % 2 == 0));
        }
        return false;
    };
    return std::ranges::all_of(
        std::views::cartesian_product(std::views::iota(-9, 10),
                                      std::views::iota(-4, 5),
                                      std::views::iota(0, 4)),
        holds);
}

// MOD and REM are the remainders of FLOOR and TRUNCATE, and FLOOR returns
// both values.
constexpr auto division_returns_two_values() -> bool {
    auto const floored = applied(builtin_op::floor, {number(-7), number(2)});
    auto const both = floored.as_values().all();
    return both.size() == 2 && both[0] == number(-4) && both[1] == number(1) &&
           yields(builtin_op::mod, {number(-7), number(2)}, number(1)) &&
           yields(builtin_op::rem, {number(-7), number(2)}, number(-1)) &&
           yields(builtin_op::floor, {number(5)}, number(5)) &&
           fails(builtin_op::mod, {number(1), number(0)});
}

// `/` of integers gives an integer when the division is exact, and a ratio
// otherwise; a zero divisor is diagnosed wherever it falls.
constexpr auto division_is_exact_or_a_ratio() -> bool {
    store_type store;
    auto const half = apply_builtin(
        builtin_op::divide, args_of({number(1), number(2)}), store, known);
    auto const *ratio =
        std::get_if<smd::cl::eval::value_ratio>(&half.as_value());
    return yields(builtin_op::divide, {number(12), number(4)}, number(3)) &&
           yields(builtin_op::divide, {number(60), number(2), number(3)},
                  number(10)) &&
           yields(builtin_op::divide, {number(-1)}, number(-1)) &&
           ratio != nullptr && store.ratio_parts(*ratio).car == number(1) &&
           store.ratio_parts(*ratio).cdr == number(2) &&
           fails(builtin_op::divide, {number(0)}) &&
           fails(builtin_op::divide, {number(0), number(0)}) &&
           smd::cl::eval::arithmetic_failure(
               builtin_op::divide, args_of({number(1), number(2), number(0)}),
               store_type{}) == condition_type::division_by_zero;
}

// The machine signals a division-by-zero for a zero divisor. Any other
// failure on rationals is a full store, a capacity failure, and a failure on
// a non-number is a type error; neither is one of these.
constexpr auto arithmetic_failures_are_classified() -> bool {
    using smd::cl::eval::arithmetic_failure;
    return arithmetic_failure(builtin_op::floor,
                              args_of({number(1), number(0)}), store_type{}) ==
               condition_type::division_by_zero &&
           arithmetic_failure(builtin_op::divide, args_of({number(0)}),
                              store_type{}) ==
               condition_type::division_by_zero &&
           !arithmetic_failure(builtin_op::divide,
                               args_of({number(1), number(2)}), store_type{}) &&
           !arithmetic_failure(builtin_op::add,
                               args_of({number(largest), number(1)}),
                               store_type{}) &&
           !arithmetic_failure(builtin_op::add, args_of({number(1), truth()}),
                               store_type{}) &&
           !arithmetic_failure(builtin_op::car, args_of({number(1)}),
                               store_type{});
}

// Running out of the digit pool is a capacity failure, as a full heap is.
constexpr auto a_full_digit_pool_is_diagnosed() -> bool {
    smd::cl::eval::heap<4, 4, 1, 1> store;
    auto const result = apply_builtin(
        builtin_op::multiply,
        args_of({number(65536), number(65536), number(65536)}), store, known);
    return result.is_error() && std::string_view{result.as_error().message} ==
                                    "bignum storage is full";
}

// A shift up or a power too large for the digit pool is refused before it
// is computed, as a full pool is diagnosed; a shift down past every bit, or
// a power of one, needs no room at all.
constexpr auto oversized_integer_results_are_refused() -> bool {
    auto const refused = [](builtin_op op, int a, int b) {
        smd::cl::eval::heap<4, 4, 1, 2> store;
        auto const result =
            apply_builtin(op, args_of({number(a), number(b)}), store, known);
        return result.is_error() &&
               std::string_view{result.as_error().message} ==
                   "bignum storage is full";
    };
    auto const gives = [](builtin_op op, int a, int b, int expected) {
        smd::cl::eval::heap<4, 4, 1, 2> store;
        auto const result =
            apply_builtin(op, args_of({number(a), number(b)}), store, known);
        return result.is_value() && result.as_value() == number(expected);
    };
    return refused(builtin_op::ash, 1, 64) &&
           refused(builtin_op::ash, 1, 2147483647) &&
           refused(builtin_op::expt, 2, 64) &&
           refused(builtin_op::expt, 3, 2147483647) &&
           gives(builtin_op::ash, -5, -2147483647, -1) &&
           gives(builtin_op::ash, 5, -2147483647, 0) &&
           gives(builtin_op::expt, -1, 2147483647, -1) &&
           gives(builtin_op::expt, 0, 2147483647, 0);
}

// Each argument of an integer function is checked for its own type, so the
// type-error names the argument and what that position needs.
constexpr auto integer_function_arguments_are_typed() -> bool {
    using smd::cl::eval::argument_type_failure;
    auto const half = argument_type_failure(
        builtin_op::gcd, args_of({number(4), truth()}), store_type{}, known);
    auto const root = argument_type_failure(
        builtin_op::isqrt, args_of({number(-1)}), store_type{}, known);
    auto const index = argument_type_failure(builtin_op::logbitp,
                                             args_of({number(-1), number(5)}),
                                             store_type{}, known);
    auto const power = argument_type_failure(
        builtin_op::expt, args_of({number(2), truth()}), store_type{}, known);
    auto const base = argument_type_failure(
        builtin_op::expt, args_of({truth(), number(2)}), store_type{}, known);
    return half && half->datum == truth() && half->expected == "INTEGER" &&
           root && root->expected == "UNSIGNED-BYTE" && index &&
           index->datum == number(-1) && index->expected == "UNSIGNED-BYTE" &&
           power && power->expected == "NUMBER" && base &&
           base->expected == "NUMBER" &&
           smd::cl::eval::arithmetic_failure(
               builtin_op::expt, args_of({number(0), number(-1)}),
               store_type{}) == condition_type::division_by_zero &&
           !smd::cl::eval::arithmetic_failure(
               builtin_op::expt, args_of({number(0), number(1)}), store_type{});
}

// /= compares every pair, not only adjacent ones; the others compare
// adjacent pairs.
constexpr auto comparisons_of_every_kind() -> bool {
    return yields(builtin_op::not_equal, {number(1), number(2), number(1)},
                  nil()) &&
           yields(builtin_op::not_equal, {number(1), number(2), number(3)},
                  truth()) &&
           yields(builtin_op::less_equal, {number(1), number(1), number(2)},
                  truth()) &&
           yields(builtin_op::greater_equal, {number(1), number(2)}, nil()) &&
           yields(builtin_op::min, {number(3), number(-1), number(2)},
                  number(-1)) &&
           yields(builtin_op::max, {number(3), number(-1), number(2)},
                  number(3));
}

// NUMBERP and INTEGERP take any object; the other predicates take numbers,
// and EVENP and ODDP take integers.
constexpr auto numeric_predicates() -> bool {
    return yields(builtin_op::numberp, {nil()}, nil()) &&
           yields(builtin_op::integerp, {number(-3)}, truth()) &&
           yields(builtin_op::zerop, {number(0)}, truth()) &&
           yields(builtin_op::plusp, {number(0)}, nil()) &&
           yields(builtin_op::minusp, {number(-1)}, truth()) &&
           yields(builtin_op::evenp, {number(-4)}, truth()) &&
           yields(builtin_op::oddp, {number(-3)}, truth()) &&
           fails(builtin_op::zerop, {nil()}) &&
           smd::cl::eval::numeric_argument_type(builtin_op::evenp, 0) ==
               "INTEGER" &&
           smd::cl::eval::numeric_argument_type(builtin_op::less, 0) ==
               "REAL" &&
           smd::cl::eval::numeric_argument_type(builtin_op::floor, 0) ==
               "REAL" &&
           smd::cl::eval::numeric_argument_type(builtin_op::add, 0) == "NUMBER";
}

// ------------------------------------------------------------------
// Arity
// ------------------------------------------------------------------

constexpr auto wrong_arity_is_diagnosed() -> bool {
    return fails(builtin_op::car, {}) &&
           fails(builtin_op::car, {nil(), nil()}) &&
           fails(builtin_op::cons, {nil()}) && fails(builtin_op::eq, {nil()});
}

// ------------------------------------------------------------------
// Installation
// ------------------------------------------------------------------

// A builtin lives in an ordinary function slot, which is what keeps it out
// of the call path as a special case (decision D12).
constexpr auto installing_fills_function_slots() -> bool {
    table_type symbols;
    auto const known_ids = install_builtins(symbols);
    if (!known_ids.has_value()) {
        return false;
    }
    auto const car = symbols.find("CAR");
    auto const plus = symbols.find("+");
    return car && plus && symbols.function(*car).has_value() &&
           *symbols.function(*car) == function_binding{builtin_op::car} &&
           *symbols.function(*plus) == function_binding{builtin_op::add} &&
           symbols.name(known_ids.value().nil) == "NIL" &&
           symbols.name(known_ids.value().t) == "T" &&
           // Nothing was put in a value or macro slot.
           !symbols.value(*car).has_value() && !symbols.macro(*car).has_value();
}

constexpr auto every_builtin_is_installed() -> bool {
    table_type symbols;
    if (!install_builtins(symbols).has_value()) {
        return false;
    }
    return std::ranges::all_of(builtins, [&symbols](auto const &entry) {
        auto const id = symbols.find(entry.name);
        return id && symbols.function(*id).has_value() &&
               *symbols.function(*id) == function_binding{entry.op};
    });
}

// Capacity is diagnosed here too: a table too small to hold the builtins
// says so rather than asserting, whether it runs out of entries or of
// characters.
constexpr auto a_table_too_small_is_diagnosed() -> bool {
    symbol_table<4, 512> symbols;
    symbol_table<192, 64> few_chars;
    return !install_builtins(symbols).has_value() &&
           !install_builtins(few_chars).has_value();
}

// A fresh table takes each name without a search, which is sound only
// because no two builtins share a name and none is one of the three names
// interned before them.
constexpr auto builtin_names_are_distinct() -> bool {
    auto const names = builtins | std::views::transform(&builtin_entry::name);
    return std::ranges::all_of(names, [&names](std::string_view name) {
        return std::ranges::count(names, name) == 1 && name != "NIL" &&
               name != "T" && name != "*GENSYM-COUNTER*";
    });
}

// A table that already holds other names installs the builtins by
// searching for each, and a name already there keeps its entry.
constexpr auto a_used_table_installs_by_searching() -> bool {
    table_type symbols;
    auto const car = symbols.intern("CAR");
    symbols.intern("FOO");
    if (!install_builtins(symbols).has_value()) {
        return false;
    }
    return symbols.find("CAR") == car &&
           *symbols.function(car) == function_binding{builtin_op::car} &&
           std::ranges::all_of(builtins, [&symbols](auto const &entry) {
               auto const id = symbols.find(entry.name);
               return id &&
                      *symbols.function(*id) == function_binding{entry.op};
           });
}

// A builtin's arity and families are in its row, and the row is reached
// from the operation without a search.
constexpr auto every_row_is_reached_from_its_operation() -> bool {
    return std::ranges::all_of(builtins, [](builtin_entry const &entry) {
        return &smd::cl::eval::row_of(entry.op) == &entry;
    });
}

constexpr auto a_set_of_families_holds_what_was_put_in_it() -> bool {
    using smd::cl::eval::builtin_families;
    using enum smd::cl::eval::builtin_family;
    auto const both = walks_list | maps_lists;
    return both.has(walks_list) && both.has(maps_lists) && !both.has(numeric) &&
           (both | numeric).has(numeric) &&
           !builtin_families{}.has(walks_list) &&
           builtin_families{numeric}.has(numeric);
}

// The families are stated in the rows. A builtin may be in several, and
// most are in none.
constexpr auto a_row_states_its_families() -> bool {
    using smd::cl::eval::builtin_families;
    using enum smd::cl::eval::builtin_family;
    auto const families = [](builtin_op op) {
        return smd::cl::eval::row_of(op).families;
    };
    return families(builtin_op::car) == builtin_families{} &&
           families(builtin_op::member) == builtin_families{walks_list} &&
           families(builtin_op::mapcar) == (walks_list | maps_lists) &&
           families(builtin_op::some) ==
               (walks_list | maps_lists | takes_sequences) &&
           families(builtin_op::union_) == (walks_list | compares_sets) &&
           families(builtin_op::add) == builtin_families{numeric} &&
           families(builtin_op::gcd) == (numeric | integer_function) &&
           families(builtin_op::ffloor) == (numeric | float_function) &&
           families(builtin_op::nstring_upcase) ==
               builtin_families{converts_in_place} &&
           families(builtin_op::characterp) == builtin_families{text_operation};
}

// The predicates answer from the row.
constexpr auto the_predicates_read_the_row() -> bool {
    using enum smd::cl::eval::builtin_family;
    return std::ranges::all_of(builtins, [](builtin_entry const &entry) {
        auto const in = entry.families;
        auto const op = entry.op;
        return smd::cl::eval::walks_list(op) == in.has(walks_list) &&
               smd::cl::eval::maps_lists(op) == in.has(maps_lists) &&
               smd::cl::eval::compares_sets(op) == in.has(compares_sets) &&
               smd::cl::eval::is_numeric(op) == in.has(numeric) &&
               smd::cl::eval::is_integer_function(op) ==
                   in.has(integer_function) &&
               smd::cl::eval::is_float_function(op) == in.has(float_function) &&
               smd::cl::eval::converts_in_place(op) ==
                   in.has(converts_in_place) &&
               smd::cl::eval::takes_sequences(op) == in.has(takes_sequences) &&
               smd::cl::eval::detail::handles_text(op) ==
                   in.has(text_operation) &&
               smd::cl::eval::arity_of(op) == entry.arity;
    });
}

} // namespace

static_assert(no_builtin_ever_unwinds());
static_assert(car_and_cdr_of_nil_are_nil());
static_assert(cons_car_cdr_round_trip());
static_assert(list_builds_a_proper_list());
static_assert(list_of_nothing_is_nil());
static_assert(car_of_a_non_list_is_diagnosed());
static_assert(null_and_not_are_the_same_test());
static_assert(nil_answers_to_three_predicates());
static_assert(consp_and_atom_are_complementary());
static_assert(eq_is_identity_not_structure());
static_assert(n_ary_arithmetic_has_identities());
static_assert(subtraction_negates_one_argument());
static_assert(comparisons_are_n_ary());
static_assert(arithmetic_on_a_non_number_is_diagnosed());
static_assert(results_past_the_fixnum_range_are_bignums());
static_assert(equal_bignums_share_a_handle());
static_assert(a_full_digit_pool_is_diagnosed());
static_assert(oversized_integer_results_are_refused());
static_assert(integer_function_arguments_are_typed());
static_assert(integer_division_rounds_four_ways());
static_assert(division_returns_two_values());
static_assert(division_is_exact_or_a_ratio());
static_assert(arithmetic_failures_are_classified());
static_assert(comparisons_of_every_kind());
static_assert(numeric_predicates());
static_assert(wrong_arity_is_diagnosed());
static_assert(installing_fills_function_slots());
static_assert(every_builtin_is_installed());
static_assert(a_table_too_small_is_diagnosed());
static_assert(builtin_names_are_distinct());
static_assert(a_used_table_installs_by_searching());
static_assert(every_row_is_reached_from_its_operation());
static_assert(a_set_of_families_holds_what_was_put_in_it());
static_assert(a_row_states_its_families());
static_assert(the_predicates_read_the_row());

TEST_CASE("BuiltinTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("BuiltinTest - NoBuiltinUnwinds") {
    CHECK(no_builtin_ever_unwinds());
}

TEST_CASE("BuiltinTest - Lists") {
    CHECK(car_and_cdr_of_nil_are_nil());
    CHECK(cons_car_cdr_round_trip());
    CHECK(list_builds_a_proper_list());
    CHECK(list_of_nothing_is_nil());
    CHECK(car_of_a_non_list_is_diagnosed());
}

TEST_CASE("BuiltinTest - Predicates") {
    CHECK(null_and_not_are_the_same_test());
    CHECK(nil_answers_to_three_predicates());
    CHECK(consp_and_atom_are_complementary());
    CHECK(eq_is_identity_not_structure());
}

TEST_CASE("BuiltinTest - Arithmetic") {
    CHECK(n_ary_arithmetic_has_identities());
    CHECK(subtraction_negates_one_argument());
    CHECK(comparisons_are_n_ary());
    CHECK(arithmetic_on_a_non_number_is_diagnosed());
    CHECK(results_past_the_fixnum_range_are_bignums());
    CHECK(equal_bignums_share_a_handle());
    CHECK(a_full_digit_pool_is_diagnosed());
    CHECK(oversized_integer_results_are_refused());
    CHECK(integer_function_arguments_are_typed());
    CHECK(integer_division_rounds_four_ways());
    CHECK(division_returns_two_values());
    CHECK(division_is_exact_or_a_ratio());
    CHECK(arithmetic_failures_are_classified());
    CHECK(comparisons_of_every_kind());
    CHECK(numeric_predicates());
    CHECK(wrong_arity_is_diagnosed());
}

TEST_CASE("BuiltinTest - Installation") {
    CHECK(installing_fills_function_slots());
    CHECK(every_builtin_is_installed());
    CHECK(a_table_too_small_is_diagnosed());
    CHECK(builtin_names_are_distinct());
    CHECK(a_used_table_installs_by_searching());
}

TEST_CASE("BuiltinTest - RowsStateArityAndFamilies") {
    CHECK(every_row_is_reached_from_its_operation());
    CHECK(a_set_of_families_holds_what_was_put_in_it());
    CHECK(a_row_states_its_families());
    CHECK(the_predicates_read_the_row());
}

namespace {
constexpr auto gensym_names_counter_and_storage() -> bool {
    table_type symbols;
    auto const installed = install_builtins(symbols);
    if (!installed.has_value())
        return false;
    store_type store;
    auto const a = smd::cl::eval::make_gensym(args_of({}), store, symbols);
    auto const b =
        smd::cl::eval::make_gensym(args_of({number(0)}), store, symbols);
    auto const text = store.make_string("lower-");
    auto const c =
        smd::cl::eval::make_gensym(args_of({text.value()}), store, symbols);
    if (!a.has_value() || !b.has_value() || !c.has_value())
        return false;
    auto const first = std::get<smd::cl::eval::value_symbol>(a.value()).id;
    auto const second = std::get<smd::cl::eval::value_symbol>(b.value()).id;
    auto const third = std::get<smd::cl::eval::value_symbol>(c.value()).id;
    if (first == second || symbols.is_interned(first) ||
        symbols.name(first) != "G0" || symbols.name(second) != "G0" ||
        symbols.name(third) != "lower-1")
        return false;
    auto const counter = *symbols.find("*GENSYM-COUNTER*");
    if (symbols.value(counter) != number(2))
        return false;
    symbols.set_value(counter, number(-1));
    if (smd::cl::eval::make_gensym(args_of({}), store, symbols).has_value())
        return false;
    if (!smd::cl::eval::make_gensym(args_of({number(4)}), store, symbols)
             .has_value())
        return false;
    smd::cl::eval::symbol_table<1, 1> tiny;
    return !smd::cl::eval::make_gensym(args_of({number(1)}), store, tiny)
                .has_value();
}
constexpr auto append_proper_prefix_final_tail_and_errors() -> bool {
    store_type store;
    auto const one = store.cons(number(1), nil());
    auto const appended = apply_builtin(
        builtin_op::append, args_of({one.value(), number(7)}), store, known);
    if (!appended.is_value())
        return false;
    auto const &cell = store.cell(smd::cl::eval::as_cons(appended.as_value()));
    auto const bad =
        apply_builtin(builtin_op::append, args_of({appended.as_value(), nil()}),
                      store, known);
    return cell.car == number(1) && cell.cdr == number(7) && bad.is_error() &&
           apply_builtin(builtin_op::append, args_of({}), store, known)
                   .as_value() == nil() &&
           apply_builtin(builtin_op::append, args_of({number(9)}), store, known)
                   .as_value() == number(9);
}
} // namespace
static_assert(gensym_names_counter_and_storage());
static_assert(append_proper_prefix_final_tail_and_errors());
TEST_CASE("BuiltinTest - GensymNamesCounterAndStorage") {
    CHECK(gensym_names_counter_and_storage());
}
TEST_CASE("BuiltinTest - AppendProperPrefixesAndArbitraryTail") {
    CHECK(append_proper_prefix_final_tail_and_errors());
}

namespace {
// One arity table serves the machine and direct calls: every builtin has a
// least count no greater than its most, and a direct call outside the range
// reports the table's own diagnostic.
constexpr auto arity_is_stated_once() -> bool {
    store_type store;
    bool const consistent =
        std::ranges::all_of(builtins, [](auto const &entry) {
            auto const arity = smd::cl::eval::arity_of(entry.op);
            return arity.least >= 0 &&
                   (arity.most < 0 || arity.least <= arity.most);
        });
    auto const short_of =
        apply_builtin(builtin_op::subtract, args_of({}), store, known);
    auto const too_many =
        apply_builtin(builtin_op::car, args_of({nil(), nil()}), store, known);
    return consistent && short_of.is_error() &&
           std::string_view{short_of.as_error().message} ==
               smd::cl::eval::arity_message(builtin_op::subtract) &&
           too_many.is_error() &&
           std::string_view{too_many.as_error().message} ==
               smd::cl::eval::arity_message(builtin_op::car);
}

// The machine signals a type-error for the argument a builtin rejected by its
// type, and nothing for a failure that is not about one argument's type.
constexpr auto a_type_failure_names_its_argument() -> bool {
    auto const list = smd::cl::eval::argument_type_failure(
        builtin_op::car, args_of({number(3)}), store_type{}, known);
    auto const sum = smd::cl::eval::argument_type_failure(
        builtin_op::add, args_of({number(1), truth(), number(2)}), store_type{},
        known);
    auto const fine = smd::cl::eval::argument_type_failure(
        builtin_op::car, args_of({nil()}), store_type{}, known);
    auto const reader = smd::cl::eval::argument_type_failure(
        builtin_op::datum, args_of({number(3)}), store_type{}, known);
    return list && list->datum == number(3) && list->expected == "LIST" &&
           sum && sum->datum == truth() && sum->expected == "NUMBER" && !fine &&
           reader && reader->expected == "TYPE-ERROR";
}

// The condition readers are a contiguous run, each naming its slot.
constexpr auto each_reader_reads_its_slot() -> bool {
    using smd::cl::eval::condition_slot;
    using smd::cl::eval::slot_read_by;
    return slot_read_by(builtin_op::format_control) ==
               condition_slot::format_control &&
           slot_read_by(builtin_op::name) == condition_slot::name &&
           !slot_read_by(builtin_op::typep) && !slot_read_by(builtin_op::car);
}

// The restart operators follow the readers and read no condition slot.
constexpr auto a_restart_operator_reads_a_slot() -> bool {
    using smd::cl::eval::slot_read_by;
    return slot_read_by(builtin_op::restart_bind) ||
           slot_read_by(builtin_op::restart_name) ||
           slot_read_by(builtin_op::cerror);
}
// RESTART-NAME reads only a restart; anything else is a type error naming
// RESTART, and the restart operators that read the control stack refuse a
// direct call.
constexpr auto restart_name_reads_only_a_restart() -> bool {
    store_type store;
    auto const refused = apply_builtin(builtin_op::restart_name,
                                       args_of({number(3)}), store, known);
    auto const failure = smd::cl::eval::argument_type_failure(
        builtin_op::restart_name, args_of({number(3)}), store_type{}, known);
    auto const stacked = apply_builtin(builtin_op::invoke_restart,
                                       args_of({nil()}), store, known);
    return refused.is_error() && failure && failure->expected == "RESTART" &&
           stacked.is_error() &&
           std::string_view{stacked.as_error().message} ==
               "function requires machine invocation" &&
           !a_restart_operator_reads_a_slot();
}
} // namespace
static_assert(arity_is_stated_once());
static_assert(a_type_failure_names_its_argument());
static_assert(each_reader_reads_its_slot());
static_assert(restart_name_reads_only_a_restart());
TEST_CASE("BuiltinTest - ArityAndTypeFailures") {
    CHECK(arity_is_stated_once());
    CHECK(a_type_failure_names_its_argument());
    CHECK(each_reader_reads_its_slot());
    CHECK(restart_name_reads_only_a_restart());
}

namespace {
// Builds the proper list of @p vs in @p store.
constexpr auto list_of(store_type &store, std::initializer_list<value> vs)
    -> value {
    return apply_builtin(builtin_op::list, args_of(vs), store, known)
        .as_value();
}

// The accessors walk cdrs and stop at the end of a list: FIRST through
// TENTH are NTH, NTHCDR past the end is nil, and LAST counts back.
constexpr auto accessors_walk_the_list() -> bool {
    store_type store;
    value const xs = list_of(store, {number(1), number(2), number(3)});
    auto const at = [&](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known);
    };
    auto const last_two = at(builtin_op::last, {xs, number(2)});
    return at(builtin_op::first, {xs}).as_value() == number(1) &&
           at(builtin_op::third, {xs}).as_value() == number(3) &&
           at(builtin_op::fourth, {xs}).as_value() == nil() &&
           at(builtin_op::nth, {number(1), xs}).as_value() == number(2) &&
           at(builtin_op::nthcdr, {number(9), xs}).as_value() == nil() &&
           store.cell(smd::cl::eval::as_cons(last_two.as_value())).car ==
               number(2) &&
           at(builtin_op::last, {xs, number(0)}).as_value() == nil() &&
           at(builtin_op::nth, {number(-1), xs}).is_error() &&
           at(builtin_op::first, {number(5)}).is_error();
}

// REVERSE and COPY-LIST make fresh cells; COPY-LIST keeps a dotted tail,
// REVERSE refuses one, and LIST* ends in its last argument.
constexpr auto copies_are_fresh() -> bool {
    store_type store;
    value const xs = list_of(store, {number(1), number(2)});
    auto const reversed =
        apply_builtin(builtin_op::reverse, args_of({xs}), store, known);
    auto const copied =
        apply_builtin(builtin_op::copy_list, args_of({xs}), store, known);
    auto const dotted = apply_builtin(
        builtin_op::list_star, args_of({number(1), number(2)}), store, known);
    auto const copied_dotted = apply_builtin(
        builtin_op::copy_list, args_of({dotted.as_value()}), store, known);
    auto const head = [&store](value const &v) {
        return store.cell(smd::cl::eval::as_cons(v));
    };
    return head(reversed.as_value()).car == number(2) &&
           copied.as_value() != xs &&
           head(copied.as_value()).car == number(1) &&
           head(dotted.as_value()).cdr == number(2) &&
           head(copied_dotted.as_value()).cdr == number(2) &&
           apply_builtin(builtin_op::reverse, args_of({dotted.as_value()}),
                         store, known)
               .is_error();
}

// The operations that call a function, and EQUAL, refuse a direct call; the
// list accessors name the argument whose type they rejected.
constexpr auto walks_need_the_machine() -> bool {
    auto const refused = applied(builtin_op::mapcar, {nil(), nil()});
    auto const equal = applied(builtin_op::equal, {nil(), nil()});
    auto const index = smd::cl::eval::argument_type_failure(
        builtin_op::nth, args_of({number(-1), nil()}), store_type{}, known);
    return refused.is_error() && equal.is_error() &&
           smd::cl::eval::walks_list(builtin_op::remove_if_not) &&
           !smd::cl::eval::walks_list(builtin_op::reverse) &&
           smd::cl::eval::maps_lists(builtin_op::mapl) &&
           !smd::cl::eval::maps_lists(builtin_op::reduce) && index &&
           index->expected == "UNSIGNED-BYTE";
}
} // namespace
static_assert(accessors_walk_the_list());
static_assert(copies_are_fresh());
static_assert(walks_need_the_machine());
TEST_CASE("BuiltinTest - ListOperations") {
    CHECK(accessors_walk_the_list());
    CHECK(copies_are_fresh());
    CHECK(walks_need_the_machine());
}

namespace {
// NREVERSE and NCONC change the cells they are given and make none:
// NREVERSE's result is the old last cell, and NCONC's is its first list.
constexpr auto destructive_operations_reuse_cells() -> bool {
    store_type store;
    value const xs = list_of(store, {number(1), number(2), number(3)});
    value const ys = list_of(store, {number(4)});
    auto const cell = [&store](value const &v) {
        return store.cell(smd::cl::eval::as_cons(v));
    };
    auto const at = [&](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known);
    };
    value const last = at(builtin_op::nthcdr, {number(2), xs}).as_value();
    auto const reversed = at(builtin_op::nreverse, {xs});
    bool const turned = reversed.as_value() == last &&
                        cell(last).car == number(3) && cell(xs).cdr == nil();
    auto const joined = at(builtin_op::nconc, {nil(), xs, ys});
    auto const replaced = at(builtin_op::rplacd, {ys, number(5)});
    return turned && joined.as_value() == xs && cell(xs).cdr == ys &&
           replaced.as_value() == ys && cell(ys).cdr == number(5) &&
           at(builtin_op::nconc, {}).as_value() == nil() &&
           at(builtin_op::nconc, {number(5), ys}).is_error() &&
           at(builtin_op::rplaca, {nil(), number(1)}).is_error();
}

// COPY-TREE copies every cons reachable through cars and cdrs, and an atom
// is its own copy.
constexpr auto copy_tree_copies_every_cons() -> bool {
    store_type store;
    value const inner = list_of(store, {number(1)});
    value const tree = list_of(store, {inner, number(2)});
    auto const copied =
        apply_builtin(builtin_op::copy_tree, args_of({tree}), store, known)
            .as_value();
    auto const cell = [&store](value const &v) {
        return store.cell(smd::cl::eval::as_cons(v));
    };
    value const copied_inner = cell(copied).car;
    return copied != tree && copied_inner != inner &&
           cell(copied_inner).car == number(1) &&
           cell(cell(copied).cdr).car == number(2) &&
           cell(cell(copied).cdr).cdr == nil() &&
           yields(builtin_op::copy_tree, {number(5)}, number(5));
}

// SUBSEQ copies the bounded elements, and a bad bound is a type failure
// naming the bound at fault.
constexpr auto subseq_checks_its_bounds() -> bool {
    store_type store;
    value const xs = list_of(store, {number(1), number(2), number(3)});
    auto const middle = apply_builtin(
        builtin_op::subseq, args_of({xs, number(1), number(2)}), store, known);
    auto const reversed = args_of({xs, number(2), number(1)});
    auto const past = args_of({xs, number(4)});
    auto const backwards = smd::cl::eval::argument_type_failure(
        builtin_op::subseq, reversed, store, known);
    auto const beyond = smd::cl::eval::argument_type_failure(
        builtin_op::subseq, past, store, known);
    auto const fine = smd::cl::eval::argument_type_failure(
        builtin_op::subseq, args_of({xs, number(3)}), store, known);
    return store.cell(smd::cl::eval::as_cons(middle.as_value())).car ==
               number(2) &&
           apply_builtin(builtin_op::subseq, reversed, store, known)
               .is_error() &&
           backwards && backwards->datum == number(1) &&
           backwards->expected == "INTEGER" && beyond &&
           beyond->datum == number(4) && !fine;
}

// ACONS puts one pair on the front; PAIRLIS puts the last key first and
// refuses lists of different lengths.
constexpr auto association_lists_are_built() -> bool {
    store_type store;
    value const keys = list_of(store, {number(1), number(2)});
    value const data = list_of(store, {number(3), number(4)});
    auto const cell = [&store](value const &v) {
        return store.cell(smd::cl::eval::as_cons(v));
    };
    auto const added =
        apply_builtin(builtin_op::acons, args_of({number(1), number(2), nil()}),
                      store, known);
    auto const paired =
        apply_builtin(builtin_op::pairlis, args_of({keys, data}), store, known);
    auto const uneven = apply_builtin(
        builtin_op::pairlis, args_of({keys, cell(data).cdr}), store, known);
    return cell(cell(added.as_value()).car).cdr == number(2) &&
           cell(added.as_value()).cdr == nil() &&
           cell(cell(paired.as_value()).car).car == number(2) &&
           cell(cell(paired.as_value()).car).cdr == number(4) &&
           uneven.is_error();
}
} // namespace
static_assert(destructive_operations_reuse_cells());
static_assert(copy_tree_copies_every_cons());
static_assert(subseq_checks_its_bounds());
static_assert(association_lists_are_built());
TEST_CASE("BuiltinTest - ListLibrary") {
    CHECK(destructive_operations_reuse_cells());
    CHECK(copy_tree_copies_every_cons());
    CHECK(subseq_checks_its_bounds());
    CHECK(association_lists_are_built());
}

namespace {
constexpr auto character(char c) -> value {
    return value{smd::cl::eval::value_character{c}};
}

// The character builtins need no machine: they take characters and answer
// with characters, codes and truth values.
constexpr auto characters_convert_and_compare() -> bool {
    return yields(builtin_op::char_upcase, {character('q')}, character('Q')) &&
           yields(builtin_op::char_code, {character('a')}, number(97)) &&
           yields(builtin_op::code_char, {number(65)}, character('A')) &&
           yields(builtin_op::code_char, {number(256)}, nil()) &&
           yields(builtin_op::digit_char_p, {character('f'), number(16)},
                  number(15)) &&
           yields(builtin_op::char_lt,
                  {character('a'), character('b'), character('c')}, truth()) &&
           yields(builtin_op::char_not_equal,
                  {character('a'), character('B'), character('A')}, nil()) &&
           yields(builtin_op::characterp, {number(1)}, nil());
}

// A builtin given the wrong type names the type it wanted.
constexpr auto character_type_failures_name_the_type() -> bool {
    store_type store;
    auto const text = store.make_string("ab").value();
    auto const failure = [&store](builtin_op op,
                                  std::initializer_list<value> vs) {
        return smd::cl::eval::argument_type_failure(op, args_of(vs), store,
                                                    known);
    };
    auto const not_character =
        failure(builtin_op::char_eq, {character('a'), text});
    auto const not_string = failure(builtin_op::char_, {number(1), number(0)});
    auto const bad_index = failure(builtin_op::char_, {text, number(2)});
    auto const not_sequence = failure(builtin_op::length, {character('a')});
    return not_character && not_character->datum == text &&
           not_character->expected == "CHARACTER" && not_string &&
           not_string->expected == "STRING" && bad_index &&
           bad_index->datum == number(2) && not_sequence &&
           not_sequence->expected == "SEQUENCE";
}

// CHAR reads a string's characters by index, LENGTH counts them, and
// COPY-SEQ makes a fresh string with the same characters.
constexpr auto strings_are_read_and_copied() -> bool {
    store_type store;
    auto const text = store.make_string("abc").value();
    auto const at = [&](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known);
    };
    auto const copied = at(builtin_op::copy_seq, {text}).as_value();
    return at(builtin_op::char_, {text, number(1)}).as_value() ==
               character('b') &&
           at(builtin_op::char_, {text, number(3)}).is_error() &&
           at(builtin_op::length, {text}).as_value() == number(3) &&
           copied != text &&
           store.string(std::get<value_string>(copied).ref) == "abc";
}

// REVERSE and SUBSEQ return a fresh string for a string, NREVERSE reverses
// the string it is given and returns it, and ELT reads an element of either
// sequence.
constexpr auto strings_are_sequences() -> bool {
    store_type store;
    auto const text = store.make_string("abc").value();
    auto const other = store.make_string("abc").value();
    auto const at = [&](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known);
    };
    auto const spelled = [&store](outcome const &made) {
        return store.string(std::get<value_string>(made.as_value()).ref);
    };
    auto const xs = at(builtin_op::list, {number(1), number(2)}).as_value();
    auto const reversed = at(builtin_op::reverse, {text});
    auto const turned = at(builtin_op::nreverse, {other});
    return spelled(reversed) == "cba" && spelled(turned) == "cba" &&
           reversed.as_value() != text && turned.as_value() == other &&
           store.string(std::get<value_string>(text).ref) == "abc" &&
           spelled(at(builtin_op::subseq, {text, number(1)})) == "bc" &&
           spelled(at(builtin_op::subseq, {text, number(1), number(1)})) ==
               "" &&
           at(builtin_op::subseq, {text, number(2), number(4)}).is_error() &&
           at(builtin_op::elt, {text, number(2)}).as_value() ==
               character('c') &&
           at(builtin_op::elt, {xs, number(1)}).as_value() == number(2) &&
           at(builtin_op::elt, {text, number(3)}).is_error() &&
           at(builtin_op::elt, {xs, number(2)}).is_error();
}

// A sequence function given an object that is no sequence names SEQUENCE,
// and a bad index names INTEGER.
constexpr auto sequence_type_failures_name_the_type() -> bool {
    store_type store;
    auto const text = store.make_string("abc").value();
    auto const failure = [&](builtin_op op, std::initializer_list<value> vs) {
        return smd::cl::eval::argument_type_failure(op, args_of(vs), store,
                                                    known);
    };
    auto const reversed = failure(builtin_op::reverse, {number(5)});
    auto const cut = failure(builtin_op::subseq, {number(5), number(0)});
    auto const past = failure(builtin_op::subseq, {text, number(4)});
    auto const read = failure(builtin_op::elt, {number(5), number(0)});
    auto const index = failure(builtin_op::elt, {text, number(3)});
    return reversed && reversed->expected == "SEQUENCE" && cut &&
           cut->expected == "SEQUENCE" && past && past->expected == "INTEGER" &&
           read && read->expected == "SEQUENCE" && index &&
           index->datum == number(3) && index->expected == "INTEGER" &&
           !failure(builtin_op::reverse, {text});
}
} // namespace
static_assert(characters_convert_and_compare());
static_assert(character_type_failures_name_the_type());
static_assert(strings_are_read_and_copied());
// A vector is a sequence: its builtins read it, and those that return a
// sequence return a fresh vector.
constexpr auto vectors_are_sequences() -> bool {
    store_type store;
    auto const at = [&](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known);
    };
    auto const text = store.make_string("ab").value();
    auto const v =
        at(builtin_op::vector_, {number(1), number(2), number(3)}).as_value();
    auto const length = [&](outcome const &made) {
        return at(builtin_op::length, {made.as_value()}).as_value();
    };
    auto const reversed = at(builtin_op::reverse, {v});
    auto const copied = at(builtin_op::copy_seq, {v});
    auto const cut = at(builtin_op::subseq, {v, number(1)});
    return length(outcome{v}) == number(3) &&
           at(builtin_op::svref, {v, number(2)}).as_value() == number(3) &&
           at(builtin_op::aref, {v, number(0)}).as_value() == number(1) &&
           at(builtin_op::aref, {text, number(1)}).as_value() ==
               character('b') &&
           at(builtin_op::svref, {text, number(0)}).is_error() &&
           at(builtin_op::svref, {v, number(3)}).is_error() &&
           at(builtin_op::elt, {v, number(1)}).as_value() == number(2) &&
           at(builtin_op::svref, {reversed.as_value(), number(0)}).as_value() ==
               number(3) &&
           at(builtin_op::svref, {v, number(0)}).as_value() == number(1) &&
           copied.as_value() != v && length(copied) == number(3) &&
           length(cut) == number(2) &&
           at(builtin_op::vectorp, {v}).as_value() == truth() &&
           at(builtin_op::vectorp, {text}).as_value() == truth() &&
           at(builtin_op::simple_vector_p, {text}).as_value() == nil() &&
           length(at(builtin_op::vector_, {})) == number(0);
}

// SVREF names SIMPLE-VECTOR and AREF names ARRAY for an object that is
// neither, and both name INTEGER for a bad index.
constexpr auto vector_type_failures_name_the_type() -> bool {
    store_type store;
    auto const v =
        apply_builtin(builtin_op::vector_, args_of({number(1)}), store, known)
            .as_value();
    auto const failure = [&](builtin_op op, std::initializer_list<value> vs) {
        return smd::cl::eval::argument_type_failure(op, args_of(vs), store,
                                                    known);
    };
    auto const simple = failure(builtin_op::svref, {number(5), number(0)});
    auto const array = failure(builtin_op::aref, {number(5), number(0)});
    auto const index = failure(builtin_op::svref, {v, number(1)});
    auto const reversed = failure(builtin_op::reverse, {v});
    return simple && simple->expected == "SIMPLE-VECTOR" && array &&
           array->expected == "ARRAY" && index &&
           index->expected == "INTEGER" && !reversed;
}

// The store builtins under SETF of ELT, SVREF, AREF and CHAR change the
// object in place and return the object stored. A vector made from a list
// does not share it, so the store leaves the list alone.
constexpr auto stores_change_the_sequence() -> bool {
    store_type store;
    auto const at = [&](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known);
    };
    auto const list = at(builtin_op::list, {number(1), number(2)}).as_value();
    auto const v = at(builtin_op::vector_, {number(1), number(2)}).as_value();
    auto const text = store.make_string("ab").value();
    auto const stored = at(builtin_op::set_svref, {v, number(1), number(7)});
    auto const in_list = at(builtin_op::set_elt, {list, number(0), number(5)});
    auto const in_text =
        at(builtin_op::set_char, {text, number(1), character('z')});
    auto const by_aref =
        at(builtin_op::set_aref, {text, number(0), character('y')});
    return stored.as_value() == number(7) &&
           at(builtin_op::svref, {v, number(1)}).as_value() == number(7) &&
           in_list.as_value() == number(5) &&
           at(builtin_op::car, {list}).as_value() == number(5) &&
           in_text.as_value() == character('z') &&
           by_aref.as_value() == character('y') &&
           store.string(std::get<value_string>(text).ref) == "yz" &&
           at(builtin_op::set_char, {text, number(0), number(1)}).is_error() &&
           at(builtin_op::set_svref, {text, number(0), number(1)}).is_error() &&
           at(builtin_op::set_elt, {v, number(2), number(1)}).is_error();
}

// A store names the sequence's type for an object that cannot hold one,
// INTEGER for a bad index, and CHARACTER for a string's non-character.
constexpr auto store_type_failures_name_the_type() -> bool {
    store_type store;
    auto const text = store.make_string("a").value();
    auto const failure = [&](builtin_op op, std::initializer_list<value> vs) {
        return smd::cl::eval::argument_type_failure(op, args_of(vs), store,
                                                    known);
    };
    auto const named = [](auto const &found, std::string_view type) {
        return found && found->expected == type;
    };
    return named(failure(builtin_op::set_elt, {number(5), number(0), nil()}),
                 "SEQUENCE") &&
           named(failure(builtin_op::set_svref, {text, number(0), nil()}),
                 "SIMPLE-VECTOR") &&
           named(failure(builtin_op::set_aref, {nil(), number(0), nil()}),
                 "ARRAY") &&
           named(failure(builtin_op::set_char, {nil(), number(0), nil()}),
                 "STRING") &&
           named(failure(builtin_op::set_char, {text, number(3), nil()}),
                 "INTEGER") &&
           named(failure(builtin_op::set_char, {text, number(0), nil()}),
                 "CHARACTER");
}

// NREVERSE of a vector relinks the vector's own list and returns the
// vector. NSTRING-UPCASE and its relatives make the conversions STRING-UPCASE
// and its relatives make, and run on the machine, as FILL and REPLACE do,
// since all of them read keyword arguments.
constexpr auto sequences_change_in_place() -> bool {
    store_type store;
    auto const at = [&](builtin_op op, std::initializer_list<value> vs) {
        return apply_builtin(op, args_of(vs), store, known);
    };
    auto const v =
        at(builtin_op::vector_, {number(1), number(2), number(3)}).as_value();
    auto const turned = at(builtin_op::nreverse, {v});
    using smd::cl::eval::case_conversion_of;
    using smd::cl::eval::converts_in_place;
    using smd::cl::eval::reads_names;
    using smd::cl::eval::text_case;
    return turned.as_value() == v &&
           at(builtin_op::svref, {v, number(0)}).as_value() == number(3) &&
           at(builtin_op::svref, {v, number(2)}).as_value() == number(1) &&
           at(builtin_op::length, {v}).as_value() == number(3) &&
           case_conversion_of(builtin_op::nstring_upcase) ==
               text_case::upcase &&
           case_conversion_of(builtin_op::nstring_capitalize) ==
               text_case::capitalize &&
           case_conversion_of(builtin_op::string_downcase) ==
               text_case::downcase &&
           !case_conversion_of(builtin_op::fill) &&
           converts_in_place(builtin_op::nstring_downcase) &&
           !converts_in_place(builtin_op::string_downcase) &&
           reads_names(builtin_op::fill) && reads_names(builtin_op::replace) &&
           reads_names(builtin_op::nstring_upcase) &&
           at(builtin_op::fill, {v, number(0)}).is_error();
}

// TYPEP answers the object types by kind, TYPE-OF names a type TYPEP
// holds of, and MAP, COERCE and CONCATENATE read the same five sequence
// type names. The names are the interned standard symbols, so an
// uninterned name spelled LIST names nothing.
constexpr auto objects_have_types() -> bool {
    store_type store;
    table_type symbols;
    auto const ids = install_builtins(symbols);
    if (!ids.has_value()) {
        return false;
    }
    standard_symbols const k = ids.value();
    auto const named = [&](std::string_view name) {
        return smd::cl::eval::symbol_value(symbols.intern(name));
    };
    auto const holds = [&](value const &object, std::string_view type) {
        return smd::cl::eval::object_typep(object, named(type), k, symbols);
    };
    auto const kind = [&](value const &object) {
        return smd::cl::eval::type_name_of(object, k, symbols);
    };
    using smd::cl::eval::sequence_shape;
    using smd::cl::eval::sequence_shape_named;
    value const none = smd::cl::eval::nil_value(k);
    value const yes = smd::cl::eval::symbol_value(k.t);
    value const keyword = named(":KEY");
    value const text = value{store.make_string("ab").value()};
    auto const v =
        apply_builtin(builtin_op::vector_, args_of({number(1)}), store, k)
            .as_value();
    auto const pair =
        apply_builtin(builtin_op::cons, args_of({none, none}), store, k)
            .as_value();
    value const character = value{smd::cl::eval::value_character{'a'}};
    value const car =
        value{smd::cl::eval::value_function{function_binding{builtin_op::car}}};
    value const stream =
        value{smd::cl::eval::value_stream{smd::cl::eval::as_cons(pair)}};
    return holds(none, "LIST") == true && holds(pair, "LIST") == true &&
           holds(v, "LIST") == false && holds(none, "CONS") == false &&
           holds(none, "NULL") == true && holds(keyword, "SYMBOL") == true &&
           holds(keyword, "KEYWORD") == true &&
           holds(named("KEY"), "KEYWORD") == false &&
           holds(yes, "BOOLEAN") == true &&
           holds(number(1), "BOOLEAN") == false &&
           holds(text, "STRING") == true && holds(v, "STRING") == false &&
           holds(text, "VECTOR") == true &&
           holds(text, "SIMPLE-VECTOR") == false &&
           holds(v, "SIMPLE-VECTOR") == true && holds(text, "ARRAY") == true &&
           holds(none, "ARRAY") == false && holds(none, "SEQUENCE") == true &&
           holds(number(1), "SEQUENCE") == false &&
           holds(car, "FUNCTION") == true &&
           holds(named("CAR"), "FUNCTION") == false &&
           holds(v, "ATOM") == true && holds(pair, "ATOM") == false &&
           !holds(number(1), "INTEGER") && !holds(number(1), "HASH-TABLE") &&
           kind(none) == "NULL" && kind(yes) == "BOOLEAN" &&
           kind(keyword) == "KEYWORD" && kind(named("KEY")) == "SYMBOL" &&
           kind(number(1)) == "FIXNUM" && kind(character) == "CHARACTER" &&
           kind(text) == "SIMPLE-STRING" && kind(v) == "SIMPLE-VECTOR" &&
           kind(pair) == "CONS" && kind(car) == "FUNCTION" &&
           holds(stream, "STREAM") == true &&
           holds(stream, "STRING-STREAM") == true &&
           holds(text, "STREAM") == false &&
           holds(none, "STRING-STREAM") == false &&
           holds(stream, "ATOM") == true &&
           holds(stream, "SEQUENCE") == false &&
           kind(stream) == "STRING-STREAM" &&
           std::ranges::all_of(
               std::array{none, yes, keyword, number(1), character, text, v,
                          pair, car, stream},
               [&](value const &object) {
                   return holds(object, kind(object)).value_or(true);
               }) &&
           sequence_shape_named(named("LIST"), symbols) ==
               sequence_shape::list &&
           sequence_shape_named(named("SIMPLE-VECTOR"), symbols) ==
               sequence_shape::vector &&
           sequence_shape_named(named("SIMPLE-STRING"), symbols) ==
               sequence_shape::string &&
           !sequence_shape_named(named("SEQUENCE"), symbols);
}

static_assert(objects_have_types());
static_assert(strings_are_sequences());
static_assert(sequences_change_in_place());
static_assert(vectors_are_sequences());
static_assert(vector_type_failures_name_the_type());
static_assert(stores_change_the_sequence());
static_assert(store_type_failures_name_the_type());
static_assert(sequence_type_failures_name_the_type());
TEST_CASE("BuiltinTest - CharactersAndStrings") {
    CHECK(characters_convert_and_compare());
    CHECK(character_type_failures_name_the_type());
    CHECK(strings_are_read_and_copied());
}
TEST_CASE("BuiltinTest - StringsAreSequences") {
    CHECK(strings_are_sequences());
    CHECK(sequence_type_failures_name_the_type());
}
TEST_CASE("BuiltinTest - SequencesChangeInPlace") {
    CHECK(sequences_change_in_place());
}
TEST_CASE("BuiltinTest - VectorsAreSequences") {
    CHECK(vectors_are_sequences());
    CHECK(vector_type_failures_name_the_type());
}
TEST_CASE("BuiltinTest - StoresChangeTheSequence") {
    CHECK(stores_change_the_sequence());
    CHECK(store_type_failures_name_the_type());
}
TEST_CASE("BuiltinTest - ObjectsHaveTypes") { CHECK(objects_have_types()); }
