// src/smd/cl/eval/condition.hpp                                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_CONDITION_HPP
#define SRC_SMD_CL_EVAL_CONDITION_HPP

#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/result_instances.hpp>
#include <smd/cl/symbol/symbol_id.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <string_view>
#include <variant>

/// The standard condition types this implementation can make and signal,
/// and the operations on a condition object that need no machine.
namespace smd::cl::eval {

// ec82520e-1eee-4ee4-90d2-10aafb11e37b
/// Returns the bit that stands for @p type in a set of condition types.
[[nodiscard]] constexpr auto condition_bit(condition_type type) -> unsigned {
    return 1U << static_cast<unsigned>(type);
}

/// Returns the set of @p types.
template <class... Types>
[[nodiscard]] constexpr auto condition_set(Types... types) -> unsigned {
    return (condition_bit(types) | ...);
}

/// One standard condition type: its name, and every type it is a subtype
/// of, itself included.
///
/// The supertypes are written out as a set rather than derived from a list
/// of parents. The graph is fixed by the standard and small, and a set makes
/// TYPEP one test of one bit, with no walk over the graph.
struct condition_type_entry {
    std::string_view name{};    ///< The type's symbol name.
    condition_type type{};      ///< The type.
    unsigned supertypes = 0;    ///< Every type it is a subtype of.
    char const *unhandled = ""; ///< The diagnostic when ERROR finds no handler.
};

/// The standard condition types, in @ref condition_type order.
inline constexpr std::array<condition_type_entry, condition_type_count>
    condition_types{{
        {"CONDITION", condition_type::condition,
         condition_set(condition_type::condition), "unhandled condition"},
        {"SERIOUS-CONDITION", condition_type::serious_condition,
         condition_set(condition_type::serious_condition,
                       condition_type::condition),
         "unhandled serious-condition"},
        {"ERROR", condition_type::error,
         condition_set(condition_type::error, condition_type::serious_condition,
                       condition_type::condition),
         "unhandled error"},
        {"WARNING", condition_type::warning,
         condition_set(condition_type::warning, condition_type::condition),
         "unhandled warning"},
        {"SIMPLE-CONDITION", condition_type::simple_condition,
         condition_set(condition_type::simple_condition,
                       condition_type::condition),
         "unhandled simple-condition"},
        {"SIMPLE-ERROR", condition_type::simple_error,
         condition_set(condition_type::simple_error,
                       condition_type::simple_condition, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled simple-error"},
        {"SIMPLE-WARNING", condition_type::simple_warning,
         condition_set(condition_type::simple_warning,
                       condition_type::simple_condition,
                       condition_type::warning, condition_type::condition),
         "unhandled simple-warning"},
        {"TYPE-ERROR", condition_type::type_error,
         condition_set(condition_type::type_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled type-error"},
        {"CONTROL-ERROR", condition_type::control_error,
         condition_set(condition_type::control_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled control-error"},
        {"PROGRAM-ERROR", condition_type::program_error,
         condition_set(condition_type::program_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled program-error"},
        {"CELL-ERROR", condition_type::cell_error,
         condition_set(condition_type::cell_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled cell-error"},
        {"UNBOUND-VARIABLE", condition_type::unbound_variable,
         condition_set(condition_type::unbound_variable,
                       condition_type::cell_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled unbound-variable"},
        {"UNDEFINED-FUNCTION", condition_type::undefined_function,
         condition_set(condition_type::undefined_function,
                       condition_type::cell_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled undefined-function"},
        {"ARITHMETIC-ERROR", condition_type::arithmetic_error,
         condition_set(condition_type::arithmetic_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled arithmetic-error"},
        {"DIVISION-BY-ZERO", condition_type::division_by_zero,
         condition_set(condition_type::division_by_zero,
                       condition_type::arithmetic_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled division-by-zero"},
        {"FLOATING-POINT-OVERFLOW", condition_type::floating_point_overflow,
         condition_set(condition_type::floating_point_overflow,
                       condition_type::arithmetic_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled floating-point-overflow"},
        {"FLOATING-POINT-INVALID-OPERATION",
         condition_type::floating_point_invalid_operation,
         condition_set(condition_type::floating_point_invalid_operation,
                       condition_type::arithmetic_error, condition_type::error,
                       condition_type::serious_condition,
                       condition_type::condition),
         "unhandled floating-point-invalid-operation"},
    }};

/// Returns true if a condition of type @p type is also of type @p super.
[[nodiscard]] constexpr auto is_subtype(condition_type type,
                                        condition_type super) -> bool {
    return (condition_types[static_cast<int>(type)].supertypes &
            condition_bit(super)) != 0;
}

/// One slot a condition can carry, the keyword that initializes it, and the
/// type that defines it.
///
/// Every standard slot belongs to a type that has at most two, so a condition
/// stores its slots in one cons cell: @c first in the car, @c second in the
/// cdr.
struct condition_slot_entry {
    std::string_view initarg{}; ///< The MAKE-CONDITION keyword.
    std::string_view reader{};  ///< The function that reads it.
    condition_type owner{};     ///< The type that defines the slot.
    bool second = false;        ///< In the cdr rather than the car.
};

/// The standard slots, in @ref condition_slot order.
inline constexpr std::array<condition_slot_entry, condition_slot_count>
    condition_slots{{
        {":FORMAT-CONTROL", "SIMPLE-CONDITION-FORMAT-CONTROL",
         condition_type::simple_condition, false},
        {":FORMAT-ARGUMENTS", "SIMPLE-CONDITION-FORMAT-ARGUMENTS",
         condition_type::simple_condition, true},
        {":DATUM", "TYPE-ERROR-DATUM", condition_type::type_error, false},
        {":EXPECTED-TYPE", "TYPE-ERROR-EXPECTED-TYPE",
         condition_type::type_error, true},
        {":NAME", "CELL-ERROR-NAME", condition_type::cell_error, false},
        {":OPERATION", "ARITHMETIC-ERROR-OPERATION",
         condition_type::arithmetic_error, false},
        {":OPERANDS", "ARITHMETIC-ERROR-OPERANDS",
         condition_type::arithmetic_error, true},
    }};
// ec82520e-1eee-4ee4-90d2-10aafb11e37b end

/// Returns true if @p v is the interned symbol named @p name in
/// @p symbols.
///
/// A standard name is a property of the interned symbol, so an uninterned
/// symbol that happens to be spelled `ERROR` names nothing. The names are
/// looked up when a program asks rather than interned in advance: a program
/// that never mentions a condition type pays nothing for it.
template <class Symbols>
[[nodiscard]] constexpr auto names_standard(value const &v,
                                            std::string_view name,
                                            Symbols const &symbols) -> bool {
    auto const *named = std::get_if<value_symbol>(&v);
    if (named == nullptr) {
        return false;
    }
    auto const interned = symbols.find(name);
    return interned && *interned == named->id;
}

/// Returns the condition type the symbol @p v names, if it is one.
template <class Symbols>
[[nodiscard]] constexpr auto condition_type_of(value const &v,
                                               Symbols const &symbols)
    -> std::optional<condition_type> {
    auto const *named = std::get_if<value_symbol>(&v);
    if (named == nullptr) {
        return std::nullopt;
    }
    auto const spelled = symbols.name(named->id);
    auto const found = std::ranges::find(condition_types, spelled,
                                         &condition_type_entry::name);
    if (found == condition_types.end() ||
        !names_standard(v, found->name, symbols)) {
        return std::nullopt;
    }
    return found->type;
}

// 0407b927-76f0-4afd-8b72-7b25b5118f44
/// Makes a condition of type @p type whose slots hold @p first and
/// @p second.
///
/// The cell is allocated even when the type has no slots. It is what makes
/// two conditions distinct objects, so EQ can tell them apart, and it is why
/// a condition is a handle rather than an immediate.
template <class Heap>
[[nodiscard]] constexpr auto make_condition_object(Heap &store,
                                                   condition_type type,
                                                   value first, value second)
    -> foundation::result<value> {
    return foundation::fmap(
        [type](value const &cell) {
            return value{value_condition{type, as_cons(cell)}};
        },
        store.cons(std::move(first), std::move(second)));
}

/// MAKE-CONDITION: a condition of the type @p args[0] names, its slots
/// initialized from the keyword arguments that follow.
///
/// A keyword names a slot only for a type that has it; any other keyword is
/// diagnosed, as is an odd number of arguments after the type.
template <class Heap, class Args, class Symbols>
[[nodiscard]] constexpr auto make_condition(Heap &store, Args const &args,
                                            standard_symbols known,
                                            Symbols const &symbols)
    -> foundation::result<value> {
    auto const type = condition_type_of(args[0], symbols);
    if (!type) {
        return foundation::parse_error{{}, "not a condition type"};
    }
    if (args.size() % 2 != 1) {
        return foundation::parse_error{
            {}, "odd number of make-condition arguments"};
    }
    struct slots {
        value first;
        value second;
    };
    auto const initialized = foundation::fold_left_short(
        args | std::views::drop(1) | std::views::chunk(2),
        slots{nil_value(known), nil_value(known)},
        [&](slots filled, auto const &pair) -> foundation::result<slots> {
            auto const &key = *pair.begin();
            auto const indices = std::views::iota(0, condition_slot_count);
            auto const slot = std::ranges::find_if(indices, [&](int index) {
                return names_standard(key, condition_slots[index].initarg,
                                      symbols) &&
                       is_subtype(*type, condition_slots[index].owner);
            });
            if (slot == indices.end()) {
                return foundation::parse_error{
                    {}, "unknown make-condition initarg"};
            }
            (condition_slots[*slot].second ? filled.second : filled.first) =
                *std::next(pair.begin());
            return filled;
        });
    return foundation::and_then(initialized, [&](slots const &filled) {
        return make_condition_object(store, *type, filled.first, filled.second);
    });
}

/// The condition SIGNAL, ERROR or WARN makes of its arguments: a condition
/// itself, a condition type with initargs, or a format control with format
/// arguments for a condition of type @p simple.
template <class Heap, class Args, class Symbols>
[[nodiscard]] constexpr auto
coerce_condition(Heap &store, Args const &args, condition_type simple,
                 standard_symbols known, Symbols const &symbols)
    -> foundation::result<value> {
    if (std::holds_alternative<value_condition>(args[0])) {
        if (args.size() != 1) {
            return foundation::parse_error{
                {}, "a condition object takes no arguments"};
        }
        return args[0];
    }
    if (std::holds_alternative<value_symbol>(args[0])) {
        return make_condition(store, args, known, symbols);
    }
    if (!std::holds_alternative<value_string>(args[0])) {
        return foundation::parse_error{
            {}, "argument must be a condition designator"};
    }
    auto const arguments = foundation::fold_left_short(
        args | std::views::drop(1) | std::views::reverse, nil_value(known),
        [&store](value tail, value const &head) {
            return store.cons(head, std::move(tail));
        });
    return foundation::and_then(arguments, [&](value const &list) {
        return make_condition_object(store, simple, args[0], list);
    });
}
// 0407b927-76f0-4afd-8b72-7b25b5118f44 end

/// TYPEP for a type specifier that is a condition type's name, T or NIL.
///
/// Other type specifiers are diagnosed rather than answered: answering them
/// needs the type system that later lanes bring.
template <class Symbols>
[[nodiscard]] constexpr auto
condition_typep(value const &object, value const &specifier,
                standard_symbols known, Symbols const &symbols)
    -> foundation::result<bool> {
    if (is_symbol(specifier, known.t)) {
        return true;
    }
    if (is_false(specifier, known)) {
        return false;
    }
    auto const type = condition_type_of(specifier, symbols);
    if (!type) {
        return foundation::parse_error{{}, "unsupported type specifier"};
    }
    auto const *condition = std::get_if<value_condition>(&object);
    return condition != nullptr && is_subtype(condition->type, *type);
}

/// Reads the slot @p slot of @p object, which must be a condition of the
/// type that defines it.
template <class Heap>
[[nodiscard]] constexpr auto
read_condition_slot(Heap const &store, value const &object, condition_slot slot)
    -> std::optional<value> {
    auto const &entry = condition_slots[static_cast<int>(slot)];
    auto const *condition = std::get_if<value_condition>(&object);
    if (condition == nullptr || !is_subtype(condition->type, entry.owner)) {
        return std::nullopt;
    }
    auto const &cell = store.cell(condition->slots);
    return entry.second ? cell.cdr : cell.car;
}

} // namespace smd::cl::eval

#endif
