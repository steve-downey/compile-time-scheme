// src/smd/cl/eval/value.hpp                                      -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_VALUE_HPP
#define SRC_SMD_CL_EVAL_VALUE_HPP

#include <smd/cl/symbol/symbol_id.hpp>

#include <cstdint>
#include <variant>

/// The evaluator: a small-step abstract machine over the elaborated core
/// tree, on the three-channel outcome of decision D13.
///
/// Everything a running program manipulates is either an immediate — a
/// fixnum, a character, a symbol id — or a capacity-free handle into the
/// @ref smd::cl::eval::heap. No runtime value type is parameterised on a
/// capacity, which is decision D14: capacities parameterise the heap,
/// because the heap is storage.
namespace smd::cl::eval {

/// Builtin operation codes are defined by builtin.hpp.
enum class builtin_op : std::uint16_t;

// 5d5f74e8-b4a3-4d0e-9b1f-0f0e3e7f7a11
/// A handle to a cons cell in a @ref heap. The default value is the
/// no-cell handle, which @ref valid rejects.
struct cons_ref {
    int index = -1; ///< Cell index, or -1 for no cell.

    /// Returns true if this handle names a cell.
    [[nodiscard]] constexpr auto valid() const -> bool { return index >= 0; }

    // HIDDEN FRIEND
    friend constexpr auto operator==(cons_ref, cons_ref) -> bool = default;
};

/// A handle to a run of characters in a @ref heap's string pool.
struct string_ref {
    int offset = 0; ///< First character's index in the pool.
    int length = 0; ///< Number of characters.

    // HIDDEN FRIEND
    friend constexpr auto operator==(string_ref, string_ref) -> bool = default;
};

/// A handle to a closure in a @ref heap.
struct closure_ref {
    int index = -1; ///< Closure index, or -1 for no closure.

    /// Returns true if this handle names a closure.
    [[nodiscard]] constexpr auto valid() const -> bool { return index >= 0; }

    // HIDDEN FRIEND
    friend constexpr auto operator==(closure_ref, closure_ref)
        -> bool = default;
};

/// A fixnum: an integer in the range of a C++ `int`.
struct value_fixnum {
    int value = 0; ///< The integer.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_fixnum, value_fixnum)
        -> bool = default;
};

/// A handle to a bignum's digits in a @ref heap's digit pool, and its sign.
///
/// The sign is the sign of the length, so the handle is two `int`s, the
/// size of a string's, and adding bignums does not widen every value.
struct bignum_ref {
    int offset = 0;        ///< First digit's index in the pool.
    int signed_length = 0; ///< Number of digits, negated for a negative bignum.

    /// Returns the number of digits.
    [[nodiscard]] constexpr auto length() const -> int {
        return signed_length < 0 ? -signed_length : signed_length;
    }

    /// Returns true if the bignum is negative.
    [[nodiscard]] constexpr auto negative() const -> bool {
        return signed_length < 0;
    }

    // HIDDEN FRIEND
    friend constexpr auto operator==(bignum_ref, bignum_ref) -> bool = default;
};

/// An integer outside the fixnum range, by handle into the heap's digit
/// pool.
///
/// The heap keeps one copy of each bignum's digits and gives every bignum
/// with that value the same handle, so comparing handles compares values,
/// as EQL of two integers must. An integer inside the fixnum range is never
/// a bignum, so an integer has one representation.
struct value_bignum {
    bignum_ref ref{}; ///< The digits and the sign.
    // HIDDEN FRIEND
    friend constexpr auto operator==(value_bignum, value_bignum)
        -> bool = default;
};

/// A ratio: a rational that is not an integer, by handle to the heap cell
/// that holds its numerator and its denominator.
///
/// The numerator and the denominator are integers in lowest terms, the
/// denominator positive and greater than one, so every ratio has one
/// representation. The heap gives every ratio with that value the same
/// cell, so comparing handles compares values, as EQL must.
struct value_ratio {
    cons_ref cell{}; ///< The numerator and the denominator.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_ratio, value_ratio)
        -> bool = default;
};

/// A character object.
/// A SINGLE-FLOAT, held as its IEEE 754 binary32 bits.
///
/// Holding the bits, not a `float`, makes equality the identity EQL needs:
/// `0.0` and `-0.0` differ, and a float equals only its own pattern. A float
/// needs no heap, and its bits take no more room than a fixnum.
struct value_single_float {
    std::uint32_t bits = 0; ///< The binary32 pattern.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_single_float, value_single_float)
        -> bool = default;
};

/// A DOUBLE-FLOAT, held as its IEEE 754 binary64 bits in two halves.
///
/// Two 32-bit halves keep the value's alignment at four bytes, so a double
/// is no larger than a bignum's handle, and `value` keeps its size.
struct value_double_float {
    std::uint32_t low = 0;  ///< The low 32 bits of the binary64 pattern.
    std::uint32_t high = 0; ///< The high 32 bits: sign, exponent, top bits.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_double_float, value_double_float)
        -> bool = default;
};

struct value_character {
    char value = 0; ///< The character.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_character, value_character)
        -> bool = default;
};

/// A symbol object, by interned id (decision D12).
///
/// `NIL` and `T` are ordinary symbols here, as ANSI says they are, not
/// alternatives of their own: `nil` is the symbol `NIL`, which is why it is
/// simultaneously the false value, the empty list, and something
/// `symbolp` answers true for. Which id that is belongs to the symbol
/// table, so a value alone cannot tell you it is `NIL` — the machine
/// resolves the name once and compares ids after.
struct value_symbol {
    symbol::symbol_id id{}; ///< The symbol.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_symbol, value_symbol)
        -> bool = default;
};

/// A string object, by handle into the heap's character pool.
struct value_string {
    string_ref ref{}; ///< The characters.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_string, value_string)
        -> bool = default;
};

/// A simple vector, by handle to its header cell in the heap.
///
/// The header's car is the length as a fixnum and its cdr is a list of the
/// elements, so a vector lives in the cons pool and adds no capacity of its
/// own. The header gives each vector its identity, empty ones included.
struct value_vector {
    cons_ref cell{}; ///< The header cell.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_vector, value_vector)
        -> bool = default;
};

/// A cons cell, by handle into the heap.
struct value_cons {
    cons_ref ref{}; ///< The cell.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_cons, value_cons) -> bool = default;
};

// cb0a8219-a6e9-457b-97fd-dd760ca4c481
/// The standard condition types a program can make, signal and handle.
/// Their names and supertypes are in <smd/cl/eval/condition.hpp>.
enum class condition_type : unsigned char {
    condition,
    serious_condition,
    error,
    warning,
    simple_condition,
    simple_error,
    simple_warning,
    type_error,
    control_error,
    program_error,
    cell_error,
    unbound_variable,
    undefined_function,
    arithmetic_error,
    division_by_zero,
    floating_point_overflow,
    floating_point_invalid_operation
};

/// How many standard condition types there are.
inline constexpr int condition_type_count = 17;

/// The standard condition slots, each named for its reader.
enum class condition_slot : unsigned char {
    format_control,
    format_arguments,
    datum,
    expected_type,
    name,
    operation,
    operands
};

/// How many standard condition slots there are.
inline constexpr int condition_slot_count = 7;

/// A condition object: its type, and a handle to the cons cell that holds
/// its slots.
///
/// A condition is an object a handler receives, binds and compares, so it is
/// a value. Its slots live in the heap like any other structure, and the
/// cell's identity is the condition's, which is what EQ compares.
struct value_condition {
    condition_type type{}; ///< The condition's type.
    cons_ref slots{};      ///< Its slots: the car and the cdr.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_condition, value_condition)
        -> bool = default;
};
// cb0a8219-a6e9-457b-97fd-dd760ca4c481 end

// 65e44d17-06c5-4265-868a-f18e1d59bb9e
/// A restart object: a handle to the cons cell that holds its name and what
/// invoking it does.
///
/// The car is the restart's name, a symbol or `nil` for an anonymous
/// restart. The cdr is the function INVOKE-RESTART calls, or, for a restart
/// the machine establishes itself, a fixnum naming the exit point that
/// invoking it unwinds to. A restart is an object a handler finds, compares
/// and passes on, so it is a value, and the cell's identity is the
/// restart's.
struct value_restart {
    cons_ref cell{}; ///< The name and the action.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_restart, value_restart)
        -> bool = default;
};
// 65e44d17-06c5-4265-868a-f18e1d59bb9e end

// 27de64b8-61b4-4213-97f6-af7621780b0d
/// A string output stream: a handle to the cons cell that holds the text
/// written to it since it was made or last emptied, and whether it is
/// closed.
///
/// The car is a list of the strings written, the latest first, so a write
/// adds one cell and one string and copies nothing already written; the
/// text is joined only when GET-OUTPUT-STREAM-STRING asks for it. No string
/// in the list is empty, so the stream is at the start of a line exactly
/// when the list is empty or its first string ends with a newline. The cdr
/// is `nil` while the stream is open and `t` once it is closed. A stream
/// changes behind its handle, so the cell's identity is the stream's.
struct value_stream {
    cons_ref cell{}; ///< The text written and the state.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_stream, value_stream)
        -> bool = default;
};
// 27de64b8-61b4-4213-97f6-af7621780b0d end

// 6c76aa23-f1b9-411e-a355-5fdc398d4f38
/// The same callable target is stored in a function slot and in a value.
using function_binding = std::variant<builtin_op, closure_ref>;

/// A function object, independent of the symbol from which it was obtained.
/// Closure handles refer to the owning machine's heap and core storage.
struct value_function {
    function_binding target{closure_ref{}}; ///< Builtin or heap closure.

    // HIDDEN FRIEND
    friend constexpr auto operator==(value_function const &,
                                     value_function const &) -> bool = default;
};

/// One Common Lisp object. Capacities belong to the owning storage.
using value =
    std::variant<value_fixnum, value_character, value_symbol, value_string,
                 value_cons, value_function, value_condition, value_restart,
                 value_vector, value_bignum, value_ratio, value_single_float,
                 value_double_float, value_stream>;
// 6c76aa23-f1b9-411e-a355-5fdc398d4f38 end
// 5d5f74e8-b4a3-4d0e-9b1f-0f0e3e7f7a11 end

/// Returns the value of the symbol @p id.
[[nodiscard]] constexpr auto symbol_value(symbol::symbol_id id) -> value {
    return value{value_symbol{id}};
}

/// Returns true if @p v is the symbol @p id.
///
/// The machine's test for `nil` (falsity, the empty list) and for `t`, both
/// of which are this question asked about a resolved id.
[[nodiscard]] constexpr auto is_symbol(value const &v, symbol::symbol_id id)
    -> bool {
    auto const *named = std::get_if<value_symbol>(&v);
    return named != nullptr && named->id == id;
}

/// The two symbols the machine must know by identity rather than by name,
/// resolved once against the symbol table it was given.
struct standard_symbols {
    symbol::symbol_id nil{}; ///< `NIL`: false, and the empty list.
    symbol::symbol_id t{};   ///< `T`: the canonical true value.

    // HIDDEN FRIEND
    friend constexpr auto operator==(standard_symbols, standard_symbols)
        -> bool = default;
};

/// Returns `nil`, the false value and the empty list.
[[nodiscard]] constexpr auto nil_value(standard_symbols known) -> value {
    return symbol_value(known.nil);
}

/// Returns the canonical Lisp truth value for @p condition: `t` or `nil`.
[[nodiscard]] constexpr auto boolean_value(bool condition,
                                           standard_symbols known) -> value {
    return symbol_value(condition ? known.t : known.nil);
}

/// Returns true if @p v is false — that is, if it is the symbol `nil`.
/// Every other object is true, which is the whole of Common Lisp's rule.
[[nodiscard]] constexpr auto is_false(value const &v, standard_symbols known)
    -> bool {
    return is_symbol(v, known.nil);
}

} // namespace smd::cl::eval

#endif
