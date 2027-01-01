// src/smd/cl/eval/builtin.hpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_BUILTIN_HPP
#define SRC_SMD_CL_EVAL_BUILTIN_HPP

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/condition.hpp>
#include <smd/cl/eval/floating.hpp>
#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/rational.hpp>
#include <smd/cl/eval/text.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/result_instances.hpp>
#include <smd/cl/foundation/trampoline.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <compare>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace smd::cl::eval {

/// A function the evaluator implements itself.
///
/// A builtin lives in a symbol's function slot exactly as a closure does
/// (decision D12), so `car` is not a special case in the call path — it is
/// a symbol whose function slot happens to hold one of these. That is also
/// why redefining one is not a language question the evaluator has to
/// answer: `(defun car ...)` overwrites the slot like any other.
enum class builtin_op : std::uint16_t {
    car,      ///< `(car list)`
    cdr,      ///< `(cdr list)`
    cons,     ///< `(cons car cdr)`
    append,   ///< Copies proper prefixes; final argument may be any object.
    gensym,   ///< Uses the symbol table and dynamic counter in the machine.
    list,     ///< `(list object...)`
    null,     ///< `(null object)`
    not_,     ///< `(not object)`, the same test as `null`
    eq,       ///< `(eq a b)`
    eql,      ///< `(eql a b)`
    atom,     ///< `(atom object)`
    consp,    ///< `(consp object)`
    symbolp,  ///< `(symbolp object)`
    length,   ///< `(length list)`
    add,      ///< `(+ number...)`
    subtract, ///< `(- number number...)`
    multiply, ///< `(* number...)`
    numeric_equal,  ///< `(= number...)`
    less,           ///< `(< number...)`
    greater,        ///< `(> number...)`
    not_equal,      ///< `(/= number...)`
    less_equal,     ///< `(<= number...)`
    greater_equal,  ///< `(>= number...)`
    one_plus,       ///< `(1+ number)`
    one_minus,      ///< `(1- number)`
    abs,            ///< `(abs number)`
    min,            ///< `(min real...)`
    max,            ///< `(max real...)`
    zerop,          ///< `(zerop number)`
    plusp,          ///< `(plusp real)`
    minusp,         ///< `(minusp real)`
    evenp,          ///< `(evenp integer)`
    oddp,           ///< `(oddp integer)`
    numberp,        ///< `(numberp object)`
    integerp,       ///< `(integerp object)`
    rationalp,      ///< `(rationalp object)`
    numerator,      ///< `(numerator rational)`
    denominator,    ///< `(denominator rational)`
    rational,       ///< `(rational real)`
    rationalize,    ///< `(rationalize real)`
    floatp,         ///< `(floatp object)`
    float_,         ///< `(float real [prototype])`
    floor,          ///< `(floor number [divisor])`; FLOOR to ROUND adjacent.
    ceiling,        ///< `(ceiling number [divisor])`
    truncate,       ///< `(truncate number [divisor])`
    round,          ///< `(round number [divisor])`
    mod,            ///< `(mod number divisor)`, the remainder of FLOOR.
    rem,            ///< `(rem number divisor)`, the remainder of TRUNCATE.
    gcd,            ///< `(gcd integer...)`; GCD to LOGBITP adjacent.
    lcm,            ///< `(lcm integer...)`
    isqrt,          ///< `(isqrt natural)`
    expt,           ///< `(expt base power)`, an integer power.
    signum,         ///< `(signum number)`
    logand,         ///< `(logand integer...)`; LOGAND to LOGEQV adjacent.
    logior,         ///< `(logior integer...)`
    logxor,         ///< `(logxor integer...)`
    logeqv,         ///< `(logeqv integer...)`
    lognot,         ///< `(lognot integer)`
    ash,            ///< `(ash integer count)`
    integer_length, ///< `(integer-length integer)`
    logcount,       ///< `(logcount integer)`
    logbitp,        ///< `(logbitp index integer)`
    ffloor,    ///< `(ffloor number [divisor])`; FFLOOR to FLOAT-RADIX adjacent.
    fceiling,  ///< `(fceiling number [divisor])`
    ftruncate, ///< `(ftruncate number [divisor])`
    fround,    ///< `(fround number [divisor])`
    sqrt,      ///< `(sqrt number)`
    exp,       ///< `(exp number)`
    log,       ///< `(log number [base])`
    sin,       ///< `(sin radians)`
    cos,       ///< `(cos radians)`
    tan,       ///< `(tan radians)`
    asin,      ///< `(asin number)`
    acos,      ///< `(acos number)`
    atan,      ///< `(atan number1 [number2])`
    sinh,      ///< `(sinh number)`
    cosh,      ///< `(cosh number)`
    tanh,      ///< `(tanh number)`
    decode_float,         ///< `(decode-float float)`
    integer_decode_float, ///< `(integer-decode-float float)`
    scale_float,          ///< `(scale-float float integer)`
    float_sign,           ///< `(float-sign float [float])`
    float_digits,         ///< `(float-digits float)`
    float_precision,      ///< `(float-precision float)`
    float_radix,          ///< `(float-radix float)`
    divide,               ///< `(/ number...)`; the last numeric function.
    funcall,              ///< Invoked by the machine, without C++ recursion.
    apply,                ///< Spreads a proper list and schedules another call.
    values,               ///< `(values object...)`: returns each argument.
    values_list,          ///< `(values-list list)`: returns each element.
    signal,               ///< Signals a condition; invoked by the machine.
    error,                ///< Signals an error; invoked by the machine.
    warn,                 ///< Signals a warning; invoked by the machine.
    handler_bind,         ///< Runs a thunk with a handler cluster established.
    make_condition,       ///< `(make-condition type initarg...)`
    typep,                ///< `(typep object type)`, for condition types.
    type_of,              ///< `(type-of object)`, a type name.
    coerce,               ///< `(coerce object type)`, to a number type.
    format_control,       ///< `(simple-condition-format-control condition)`
    format_arguments,     ///< `(simple-condition-format-arguments condition)`
    datum,                ///< `(type-error-datum condition)`
    expected_type,        ///< `(type-error-expected-type condition)`
    name,                 ///< `(cell-error-name condition)`
    operation,            ///< `(arithmetic-error-operation condition)`
    operands,             ///< `(arithmetic-error-operands condition)`
    restart_bind,         ///< Runs a thunk with a restart cluster established.
    compute_restarts,     ///< `(compute-restarts [condition])`
    find_restart,         ///< `(find-restart identifier [condition])`
    invoke_restart,       ///< `(invoke-restart restart argument...)`
    restart_name,         ///< `(restart-name restart)`
    abort,                ///< `(abort [condition])`
    continue_,            ///< `(continue [condition])`
    muffle_warning,       ///< `(muffle-warning [condition])`
    store_value,          ///< `(store-value value [condition])`
    use_value,            ///< `(use-value value [condition])`
    cerror,          ///< `(cerror continue-format-control datum argument...)`
    equal,           ///< `(equal a b)`; compares structure on the machine.
    equalp,          ///< `(equalp a b)`; as EQUAL, more leniently.
    first,           ///< `(first list)`; FIRST through TENTH are adjacent.
    second,          ///< `(second list)`
    third,           ///< `(third list)`
    fourth,          ///< `(fourth list)`
    fifth,           ///< `(fifth list)`
    sixth,           ///< `(sixth list)`
    seventh,         ///< `(seventh list)`
    eighth,          ///< `(eighth list)`
    ninth,           ///< `(ninth list)`
    tenth,           ///< `(tenth list)`
    rest,            ///< `(rest list)`
    nth,             ///< `(nth n list)`
    nthcdr,          ///< `(nthcdr n list)`
    last,            ///< `(last list [n])`
    list_star,       ///< `(list* object... list)`
    copy_list,       ///< `(copy-list list)`
    reverse,         ///< `(reverse list)`
    nconc,           ///< `(nconc list...)`; joins the lists in place.
    nreverse,        ///< `(nreverse list)`; reverses the cells in place.
    rplaca,          ///< `(rplaca cons object)`
    rplacd,          ///< `(rplacd cons object)`
    subseq,          ///< `(subseq list start [end])`
    copy_tree,       ///< `(copy-tree tree)`
    acons,           ///< `(acons key datum alist)`
    pairlis,         ///< `(pairlis keys data [alist])`
    elt,             ///< `(elt sequence index)`
    vector_,         ///< `(vector object...)`
    vectorp,         ///< `(vectorp object)`; true of a string too.
    simple_vector_p, ///< `(simple-vector-p object)`
    svref,           ///< `(svref simple-vector index)`
    aref,            ///< `(aref vector index)`, of one index only.
    make_array,      ///< `(make-array dimension &key ...)`, of one.
    set_elt,         ///< `(%set-elt sequence index object)`: SETF of ELT.
    set_svref,       ///< `(%set-svref vector index object)`: of SVREF.
    set_aref,        ///< `(%set-aref vector index object)`: of AREF.
    set_char,        ///< `(%set-char string index character)`: of CHAR.
    prin1_to_string, ///< `(prin1-to-string object)`
    princ_to_string, ///< `(princ-to-string object)`
    write_to_string, ///< `(write-to-string object &key escape base radix)`
    format_,         ///< `(format destination control argument...)`
    make_string_output_stream, ///< `(make-string-output-stream)`
    get_output_stream_string,  ///< `(get-output-stream-string stream)`
    write_string, ///< `(write-string string &optional stream &key start end)`
    write_line,   ///< `(write-line string &optional stream &key start end)`
    write_char,   ///< `(write-char character &optional stream)`
    terpri,       ///< `(terpri &optional stream)`
    fresh_line,   ///< `(fresh-line &optional stream)`
    prin1,        ///< `(prin1 object &optional stream)`
    princ,        ///< `(princ object &optional stream)`
    print,        ///< `(print object &optional stream)`
    write_,       ///< `(write object &key stream escape base radix)`
    streamp,      ///< `(streamp object)`
    output_stream_p,     ///< `(output-stream-p stream)`
    input_stream_p,      ///< `(input-stream-p stream)`
    open_stream_p,       ///< `(open-stream-p stream)`
    close,               ///< `(close stream &key abort)`
    characterp,          ///< `(characterp object)`
    stringp,             ///< `(stringp object)`
    string,              ///< `(string designator)`; reads a symbol's name.
    char_code,           ///< `(char-code character)`
    code_char,           ///< `(code-char code)`
    char_upcase,         ///< `(char-upcase character)`
    char_downcase,       ///< `(char-downcase character)`
    upper_case_p,        ///< `(upper-case-p character)`
    lower_case_p,        ///< `(lower-case-p character)`
    alpha_char_p,        ///< `(alpha-char-p character)`
    alphanumericp,       ///< `(alphanumericp character)`
    digit_char_p,        ///< `(digit-char-p character [radix])`
    char_eq,             ///< `(char= character...)`; CHAR= to CHAR>= in order.
    char_ne,             ///< `(char/= character...)`
    char_lt,             ///< `(char< character...)`
    char_gt,             ///< `(char> character...)`
    char_le,             ///< `(char<= character...)`
    char_ge,             ///< `(char>= character...)`
    char_equal,          ///< `(char-equal character...)`, ignoring case.
    char_not_equal,      ///< `(char-not-equal character...)`
    char_lessp,          ///< `(char-lessp character...)`
    char_greaterp,       ///< `(char-greaterp character...)`
    char_not_greaterp,   ///< `(char-not-greaterp character...)`
    char_not_lessp,      ///< `(char-not-lessp character...)`
    char_,               ///< `(char string index)`
    schar,               ///< `(schar string index)`
    copy_seq,            ///< `(copy-seq sequence)`
    make_string,         ///< `(make-string size &key initial-element)`
    string_eq,           ///< `(string= a b &key ...)`; STRING= to STRING>=.
    string_ne,           ///< `(string/= a b &key ...)`
    string_lt,           ///< `(string< a b &key ...)`
    string_gt,           ///< `(string> a b &key ...)`
    string_le,           ///< `(string<= a b &key ...)`
    string_ge,           ///< `(string>= a b &key ...)`
    string_equal,        ///< `(string-equal a b &key ...)`, ignoring case.
    string_not_equal,    ///< `(string-not-equal a b &key ...)`
    string_lessp,        ///< `(string-lessp a b &key ...)`
    string_greaterp,     ///< `(string-greaterp a b &key ...)`
    string_not_greaterp, ///< `(string-not-greaterp a b &key ...)`
    string_not_lessp,    ///< `(string-not-lessp a b &key ...)`
    string_upcase,       ///< `(string-upcase designator &key start end)`
    string_downcase,     ///< `(string-downcase designator &key start end)`
    string_capitalize,   ///< `(string-capitalize designator &key start end)`
    nstring_upcase,      ///< `(nstring-upcase string &key start end)`
    nstring_downcase,    ///< `(nstring-downcase string &key start end)`
    nstring_capitalize,  ///< `(nstring-capitalize string &key start end)`
    fill,                ///< `(fill sequence item &key start end)`
    replace,             ///< `(replace sequence sequence &key ...)`
    concatenate,         ///< `(concatenate result-type sequence...)`
    map_,                ///< `(map result-type function sequence...)`
    map_into,            ///< `(map-into sequence function sequence...)`
    string_trim,         ///< `(string-trim bag designator)`
    string_left_trim,    ///< `(string-left-trim bag designator)`
    string_right_trim,   ///< `(string-right-trim bag designator)`
    member,              ///< `(member item list &key test test-not key)`
    assoc,               ///< `(assoc item alist &key test test-not key)`
    rassoc,              ///< `(rassoc item alist &key test test-not key)`
    member_if,           ///< `(member-if predicate list &key key)`
    member_if_not,       ///< `(member-if-not predicate list &key key)`
    assoc_if,            ///< `(assoc-if predicate alist &key key)`
    assoc_if_not,        ///< `(assoc-if-not predicate alist &key key)`
    rassoc_if,           ///< `(rassoc-if predicate alist &key key)`
    rassoc_if_not,       ///< `(rassoc-if-not predicate alist &key key)`
    mapcar,              ///< `(mapcar function list...)`
    mapc,                ///< `(mapc function list...)`
    mapcan,              ///< `(mapcan function list...)`
    maplist,             ///< `(maplist function list...)`
    mapl,                ///< `(mapl function list...)`
    mapcon,              ///< `(mapcon function list...)`
    some,                ///< `(some predicate list...)`
    every,               ///< `(every predicate list...)`
    notany,              ///< `(notany predicate list...)`
    notevery,            ///< `(notevery predicate list...)`
    reduce,              ///< `(reduce function list &key ...)`
    find,                ///< `(find item list &key ...)`
    find_if,             ///< `(find-if predicate list &key ...)`
    find_if_not,         ///< `(find-if-not predicate list &key ...)`
    position,            ///< `(position item list &key ...)`
    position_if,         ///< `(position-if predicate list &key ...)`
    position_if_not,     ///< `(position-if-not predicate list &key ...)`
    count,               ///< `(count item list &key ...)`
    count_if,            ///< `(count-if predicate list &key ...)`
    count_if_not,        ///< `(count-if-not predicate list &key ...)`
    remove,              ///< `(remove item list &key ...)`
    remove_if,           ///< `(remove-if predicate list &key ...)`
    remove_if_not,       ///< `(remove-if-not predicate list &key ...)`
    delete_,             ///< `(delete item list &key ...)`
    delete_if,           ///< `(delete-if predicate list &key ...)`
    delete_if_not,       ///< `(delete-if-not predicate list &key ...)`
    sort,                ///< `(sort list predicate &key key)`
    stable_sort,         ///< `(stable-sort list predicate &key key)`
    union_,              ///< `(union list list &key test test-not key)`
    intersection,        ///< `(intersection list list &key ...)`
    set_difference,      ///< `(set-difference list list &key ...)`
    subsetp,             ///< `(subsetp list list &key ...)`
    adjoin,              ///< `(adjoin item list &key test test-not key)`
    subst,               ///< `(subst new old tree &key test test-not key)`
    search,              ///< `(search sequence sequence &key ...)`
    mismatch             ///< `(mismatch sequence sequence &key ...)`
};

/// A family of builtins that one piece of the evaluator treats alike. A
/// builtin may be in several, and most are in none.
enum class builtin_family : std::uint16_t {
    walks_list = 1U << 0U, ///< Walks a list and calls a function it is passed.
    maps_lists = 1U << 1U, ///< A MAP function, or SOME and its relatives.
    compares_sets = 1U << 2U,     ///< Compares two lists as sets, or ADJOIN.
    numeric = 1U << 3U,           ///< Takes numbers: `+` through `/`.
    integer_function = 1U << 4U,  ///< GCD through LOGBITP.
    float_function = 1U << 5U,    ///< FFLOOR through FLOAT-RADIX.
    converts_in_place = 1U << 6U, ///< The NSTRING- case conversions.
    takes_sequences = 1U << 7U,   ///< Runs on a list, a string or a vector.
    text_operation = 1U << 8U,    ///< What `apply_text_operation` runs.
};

/// The set of families one builtin is in.
struct builtin_families {
    std::uint16_t bits = 0; ///< One bit for each @ref builtin_family.

    /// The empty set.
    constexpr builtin_families() = default;
    /// The set that holds only @p family.
    constexpr builtin_families(builtin_family family); // NOLINT(*-explicit-*)

    /// Returns true if @p family is in this set.
    [[nodiscard]] constexpr auto has(builtin_family family) const -> bool;

    // HIDDEN FRIEND
    friend constexpr auto operator==(builtin_families, builtin_families)
        -> bool = default;
};

/// Returns the set that holds @p left and everything in @p right.
[[nodiscard]] constexpr auto operator|(builtin_families left,
                                       builtin_families right)
    -> builtin_families;
/// Returns the set that holds @p left and @p right.
[[nodiscard]] constexpr auto operator|(builtin_family left,
                                       builtin_family right)
    -> builtin_families;

constexpr builtin_families::builtin_families(builtin_family family)
    : bits{static_cast<std::uint16_t>(family)} {}

constexpr auto builtin_families::has(builtin_family family) const -> bool {
    return (bits & static_cast<std::uint16_t>(family)) != 0;
}

constexpr auto operator|(builtin_families left, builtin_families right)
    -> builtin_families {
    builtin_families both;
    both.bits = static_cast<std::uint16_t>(left.bits | right.bits);
    return both;
}

constexpr auto operator|(builtin_family left, builtin_family right)
    -> builtin_families {
    return builtin_families{left} | builtin_families{right};
}

// The predicates from here to @ref takes_sequences, and @ref arity_of, read
// the builtin's row in @ref builtins, where its families and its arity are
// stated. They do not depend on where an operation stands in
// @ref builtin_op. The functions that map a run of operations onto an
// enumeration by offset, such as @ref rounding_of and @ref slot_read_by,
// still do.

/// Returns true if @p op walks a list and calls a function the program
/// passes it, and so runs on the machine as a sequence of states.
[[nodiscard]] constexpr auto walks_list(builtin_op op) -> bool;

/// Returns true if @p op is one of the MAP functions or SOME and its
/// relatives, which walk one or more lists in step and take no keyword
/// arguments.
[[nodiscard]] constexpr auto maps_lists(builtin_op op) -> bool;

/// Returns true if @p op compares the elements of two lists as sets, or
/// adds an item to a list as ADJOIN does.
[[nodiscard]] constexpr auto compares_sets(builtin_op op) -> bool;

/// Returns true if @p op is one of the numeric functions, `+` through `/`,
/// which take numbers and are applied by one function.
[[nodiscard]] constexpr auto is_numeric(builtin_op op) -> bool;

/// Returns true if @p op is one of the integer functions, GCD through
/// LOGBITP, which @ref detail::apply_integer_function applies. EXPT and
/// SIGNUM are among them although they also take ratios.
[[nodiscard]] constexpr auto is_integer_function(builtin_op op) -> bool;

/// Returns true if @p op is one of the float functions, FFLOOR through
/// FLOAT-RADIX, which compute with floats whatever their arguments are.
[[nodiscard]] constexpr auto is_float_function(builtin_op op) -> bool;

/// How an integer division rounds its quotient: toward negative infinity,
/// toward positive infinity, toward zero, or to the nearest integer with
/// ties to even. The order is that of FLOOR, CEILING, TRUNCATE and ROUND.
enum class rounding : unsigned char { floor, ceiling, truncate, round };

/// Returns how @p op rounds, if it is FLOOR, CEILING, TRUNCATE or ROUND, or
/// MOD or REM, the remainders of FLOOR and TRUNCATE.
[[nodiscard]] constexpr auto rounding_of(builtin_op op)
    -> std::optional<rounding> {
    if (op == builtin_op::mod) {
        return rounding::floor;
    }
    if (op == builtin_op::rem) {
        return rounding::truncate;
    }
    int const offset =
        static_cast<int>(op) - static_cast<int>(builtin_op::floor);
    if (offset < 0 || offset >= 4) {
        return std::nullopt;
    }
    return static_cast<rounding>(offset);
}

/// Returns how @p op rounds its quotient, if it is FFLOOR, FCEILING,
/// FTRUNCATE or FROUND.
[[nodiscard]] constexpr auto float_rounding_of(builtin_op op)
    -> std::optional<rounding> {
    int const offset =
        static_cast<int>(op) - static_cast<int>(builtin_op::ffloor);
    if (offset < 0 || offset >= 4) {
        return std::nullopt;
    }
    return static_cast<rounding>(offset);
}

/// Returns the comparison @p op makes and whether it ignores case, if it is
/// one of CHAR= through CHAR-NOT-LESSP.
[[nodiscard]] constexpr auto char_order_of(builtin_op op)
    -> std::optional<std::pair<text_order, bool>> {
    int const offset =
        static_cast<int>(op) - static_cast<int>(builtin_op::char_eq);
    if (offset < 0 || offset >= 2 * text_order_count) {
        return std::nullopt;
    }
    return std::pair{static_cast<text_order>(offset % text_order_count),
                     offset >= text_order_count};
}

/// Returns the comparison @p op makes and whether it ignores case, if it is
/// one of STRING= through STRING-NOT-LESSP.
[[nodiscard]] constexpr auto string_order_of(builtin_op op)
    -> std::optional<std::pair<text_order, bool>> {
    int const offset =
        static_cast<int>(op) - static_cast<int>(builtin_op::string_eq);
    if (offset < 0 || offset >= 2 * text_order_count) {
        return std::nullopt;
    }
    return std::pair{static_cast<text_order>(offset % text_order_count),
                     offset >= text_order_count};
}

/// Returns the conversion @p op makes, if it is STRING-UPCASE,
/// STRING-DOWNCASE or STRING-CAPITALIZE, or one of the NSTRING- forms that
/// follow them in the same order.
[[nodiscard]] constexpr auto case_conversion_of(builtin_op op)
    -> std::optional<text_case> {
    int const offset =
        static_cast<int>(op) - static_cast<int>(builtin_op::string_upcase);
    if (offset < 0 || offset >= 6) {
        return std::nullopt;
    }
    return static_cast<text_case>(offset % 3);
}

/// Returns true if @p op is NSTRING-UPCASE, NSTRING-DOWNCASE or
/// NSTRING-CAPITALIZE, which convert a string in place.
[[nodiscard]] constexpr auto converts_in_place(builtin_op op) -> bool;

/// Returns which ends STRING-TRIM, STRING-LEFT-TRIM or STRING-RIGHT-TRIM
/// trims, as a pair of left and right, if @p op is one of them.
[[nodiscard]] constexpr auto trimmed_ends_of(builtin_op op)
    -> std::optional<std::pair<bool, bool>> {
    switch (op) {
    case builtin_op::string_trim:
        return std::pair{true, true};
    case builtin_op::string_left_trim:
        return std::pair{true, false};
    case builtin_op::string_right_trim:
        return std::pair{false, true};
    default:
        return std::nullopt;
    }
}

/// Returns true if @p op reads a string designator, a type name or keyword
/// arguments, which need the symbol table's names, so that the machine runs
/// it.
[[nodiscard]] constexpr auto reads_names(builtin_op op) -> bool {
    return op == builtin_op::string || op == builtin_op::make_string ||
           op == builtin_op::make_array || op == builtin_op::concatenate ||
           string_order_of(op).has_value() ||
           case_conversion_of(op).has_value() ||
           trimmed_ends_of(op).has_value() || op == builtin_op::fill ||
           op == builtin_op::replace;
}

/// Returns true if @p op is a sequence function that the machine runs on
/// a list, a string or a vector alike, by walking a fresh list of the
/// elements. The list functions proper, such as MEMBER, MAPCAR and SORT,
/// take lists only.
[[nodiscard]] constexpr auto takes_sequences(builtin_op op) -> bool;

/// Returns the slot a condition reader reads, if @p op is one.
[[nodiscard]] constexpr auto slot_read_by(builtin_op op)
    -> std::optional<condition_slot> {
    int const offset =
        static_cast<int>(op) - static_cast<int>(builtin_op::format_control);
    if (offset < 0 || offset >= condition_slot_count) {
        return std::nullopt;
    }
    return static_cast<condition_slot>(offset);
}

/// How many arguments a builtin takes: at least @c least and at most
/// @c most, where a @c most of -1 means any number more.
struct builtin_arity {
    int least = 0;
    int most = -1;

    // HIDDEN FRIEND
    friend constexpr auto operator==(builtin_arity, builtin_arity)
        -> bool = default;
};

// 17133e21-d839-407d-ae6e-5d4c824ff450
/// Returns how many arguments @p op takes.
///
/// Both @ref apply_builtin and the machine check a call against this one
/// table, so a builtin's arity is stated once: the machine signals a
/// `program-error` from it, and a direct call to @ref apply_builtin reports
/// the same failure as a diagnosed error.
[[nodiscard]] constexpr auto arity_of(builtin_op op) -> builtin_arity;

/// Returns the diagnostic for a call to @p op with the wrong number of
/// arguments.
[[nodiscard]] constexpr auto arity_message(builtin_op op) -> char const * {
    switch (op) {
    case builtin_op::gensym:
        return "wrong number of arguments to gensym";
    case builtin_op::subtract:
        return "- needs at least one argument";
    case builtin_op::divide:
        return "/ needs at least one argument";
    case builtin_op::numeric_equal:
    case builtin_op::less:
    case builtin_op::greater:
    case builtin_op::not_equal:
    case builtin_op::less_equal:
    case builtin_op::greater_equal:
        return "a numeric comparison needs at least one argument";
    case builtin_op::funcall:
    case builtin_op::apply:
        return "wrong number of arguments";
    default:
        return "wrong number of arguments to a builtin function";
    }
}
// 17133e21-d839-407d-ae6e-5d4c824ff450 end

/// One builtin: its ANSI name, spelled as the reader's `:upcase` read case
/// leaves it, the operation it names, how many arguments it takes, and the
/// families it is in.
///
/// A row is built from all four, so a builtin cannot be added with its
/// arity or its families left to a default.
struct builtin_entry {
    std::string_view name;     ///< The symbol name to install it under.
    builtin_op op;             ///< What it does.
    builtin_arity arity;       ///< How many arguments it takes.
    builtin_families families; ///< The families it is in.

    constexpr builtin_entry(std::string_view name, builtin_op op,
                            builtin_arity arity, builtin_families families);

    // HIDDEN FRIEND
    friend constexpr auto operator==(builtin_entry, builtin_entry)
        -> bool = default;
};

constexpr builtin_entry::builtin_entry(std::string_view name, builtin_op op,
                                       builtin_arity arity,
                                       builtin_families families)
    : name{name}, op{op}, arity{arity}, families{families} {}

// 9c1c6a0d-3a34-4b0f-9b6a-0a4a9f2d5e10
/// Every builtin, as name/operation pairs; the interpreter installs these
/// into function slots before it runs anything.
inline constexpr std::array<builtin_entry, 273> builtins = [] {
    using enum builtin_family;
    return std::array<builtin_entry, 273>{{
        {"APPEND", builtin_op::append, {0, -1}, {}},
        {"GENSYM", builtin_op::gensym, {0, 1}, {}},
        {"FUNCALL", builtin_op::funcall, {1, -1}, {}},
        {"APPLY", builtin_op::apply, {2, -1}, {}},
        {"CAR", builtin_op::car, {1, 1}, {}},
        {"CDR", builtin_op::cdr, {1, 1}, {}},
        {"CONS", builtin_op::cons, {2, 2}, {}},
        {"LIST", builtin_op::list, {0, -1}, {}},
        {"NULL", builtin_op::null, {1, 1}, {}},
        {"NOT", builtin_op::not_, {1, 1}, {}},
        {"EQ", builtin_op::eq, {2, 2}, {}},
        {"EQL", builtin_op::eql, {2, 2}, {}},
        {"ATOM", builtin_op::atom, {1, 1}, {}},
        {"CONSP", builtin_op::consp, {1, 1}, {}},
        {"SYMBOLP", builtin_op::symbolp, {1, 1}, {}},
        {"LENGTH", builtin_op::length, {1, 1}, {}},
        {"+", builtin_op::add, {0, -1}, numeric},
        {"-", builtin_op::subtract, {1, -1}, numeric},
        {"*", builtin_op::multiply, {0, -1}, numeric},
        {"=", builtin_op::numeric_equal, {1, -1}, numeric},
        {"<", builtin_op::less, {1, -1}, numeric},
        {">", builtin_op::greater, {1, -1}, numeric},
        {"/=", builtin_op::not_equal, {1, -1}, numeric},
        {"<=", builtin_op::less_equal, {1, -1}, numeric},
        {">=", builtin_op::greater_equal, {1, -1}, numeric},
        {"1+", builtin_op::one_plus, {1, 1}, numeric},
        {"1-", builtin_op::one_minus, {1, 1}, numeric},
        {"ABS", builtin_op::abs, {1, 1}, numeric},
        {"MIN", builtin_op::min, {1, -1}, numeric},
        {"MAX", builtin_op::max, {1, -1}, numeric},
        {"ZEROP", builtin_op::zerop, {1, 1}, numeric},
        {"PLUSP", builtin_op::plusp, {1, 1}, numeric},
        {"MINUSP", builtin_op::minusp, {1, 1}, numeric},
        {"EVENP", builtin_op::evenp, {1, 1}, numeric},
        {"ODDP", builtin_op::oddp, {1, 1}, numeric},
        {"NUMBERP", builtin_op::numberp, {1, 1}, numeric},
        {"INTEGERP", builtin_op::integerp, {1, 1}, numeric},
        {"RATIONALP", builtin_op::rationalp, {1, 1}, numeric},
        {"NUMERATOR", builtin_op::numerator, {1, 1}, numeric},
        {"DENOMINATOR", builtin_op::denominator, {1, 1}, numeric},
        {"RATIONAL", builtin_op::rational, {1, 1}, numeric},
        {"RATIONALIZE", builtin_op::rationalize, {1, 1}, numeric},
        {"FLOATP", builtin_op::floatp, {1, 1}, numeric},
        {"FLOAT", builtin_op::float_, {1, 2}, numeric},
        {"FLOOR", builtin_op::floor, {1, 2}, numeric},
        {"CEILING", builtin_op::ceiling, {1, 2}, numeric},
        {"TRUNCATE", builtin_op::truncate, {1, 2}, numeric},
        {"ROUND", builtin_op::round, {1, 2}, numeric},
        {"MOD", builtin_op::mod, {2, 2}, numeric},
        {"REM", builtin_op::rem, {2, 2}, numeric},
        {"GCD", builtin_op::gcd, {0, -1}, numeric | integer_function},
        {"LCM", builtin_op::lcm, {0, -1}, numeric | integer_function},
        {"ISQRT", builtin_op::isqrt, {1, 1}, numeric | integer_function},
        {"EXPT", builtin_op::expt, {2, 2}, numeric | integer_function},
        {"SIGNUM", builtin_op::signum, {1, 1}, numeric | integer_function},
        {"LOGAND", builtin_op::logand, {0, -1}, numeric | integer_function},
        {"LOGIOR", builtin_op::logior, {0, -1}, numeric | integer_function},
        {"LOGXOR", builtin_op::logxor, {0, -1}, numeric | integer_function},
        {"LOGEQV", builtin_op::logeqv, {0, -1}, numeric | integer_function},
        {"LOGNOT", builtin_op::lognot, {1, 1}, numeric | integer_function},
        {"ASH", builtin_op::ash, {2, 2}, numeric | integer_function},
        {"INTEGER-LENGTH",
         builtin_op::integer_length,
         {1, 1},
         numeric | integer_function},
        {"LOGCOUNT", builtin_op::logcount, {1, 1}, numeric | integer_function},
        {"LOGBITP", builtin_op::logbitp, {2, 2}, numeric | integer_function},
        {"FFLOOR", builtin_op::ffloor, {1, 2}, numeric | float_function},
        {"FCEILING", builtin_op::fceiling, {1, 2}, numeric | float_function},
        {"FTRUNCATE", builtin_op::ftruncate, {1, 2}, numeric | float_function},
        {"FROUND", builtin_op::fround, {1, 2}, numeric | float_function},
        {"SQRT", builtin_op::sqrt, {1, 1}, numeric | float_function},
        {"EXP", builtin_op::exp, {1, 1}, numeric | float_function},
        {"LOG", builtin_op::log, {1, 2}, numeric | float_function},
        {"SIN", builtin_op::sin, {1, 1}, numeric | float_function},
        {"COS", builtin_op::cos, {1, 1}, numeric | float_function},
        {"TAN", builtin_op::tan, {1, 1}, numeric | float_function},
        {"ASIN", builtin_op::asin, {1, 1}, numeric | float_function},
        {"ACOS", builtin_op::acos, {1, 1}, numeric | float_function},
        {"ATAN", builtin_op::atan, {1, 2}, numeric | float_function},
        {"SINH", builtin_op::sinh, {1, 1}, numeric | float_function},
        {"COSH", builtin_op::cosh, {1, 1}, numeric | float_function},
        {"TANH", builtin_op::tanh, {1, 1}, numeric | float_function},
        {"DECODE-FLOAT",
         builtin_op::decode_float,
         {1, 1},
         numeric | float_function},
        {"INTEGER-DECODE-FLOAT",
         builtin_op::integer_decode_float,
         {1, 1},
         numeric | float_function},
        {"SCALE-FLOAT",
         builtin_op::scale_float,
         {2, 2},
         numeric | float_function},
        {"FLOAT-SIGN",
         builtin_op::float_sign,
         {1, 2},
         numeric | float_function},
        {"FLOAT-DIGITS",
         builtin_op::float_digits,
         {1, 1},
         numeric | float_function},
        {"FLOAT-PRECISION",
         builtin_op::float_precision,
         {1, 1},
         numeric | float_function},
        {"FLOAT-RADIX",
         builtin_op::float_radix,
         {1, 1},
         numeric | float_function},
        {"/", builtin_op::divide, {1, -1}, numeric},
        {"VALUES", builtin_op::values, {0, -1}, {}},
        {"VALUES-LIST", builtin_op::values_list, {1, 1}, {}},
        {"SIGNAL", builtin_op::signal, {1, -1}, {}},
        {"ERROR", builtin_op::error, {1, -1}, {}},
        {"WARN", builtin_op::warn, {1, -1}, {}},
        {"%HANDLER-BIND", builtin_op::handler_bind, {2, 2}, {}},
        {"MAKE-CONDITION", builtin_op::make_condition, {1, -1}, {}},
        {"TYPEP", builtin_op::typep, {2, 3}, {}},
        {"TYPE-OF", builtin_op::type_of, {1, 1}, {}},
        {"COERCE", builtin_op::coerce, {2, 2}, {}},
        {"SIMPLE-CONDITION-FORMAT-CONTROL",
         builtin_op::format_control,
         {1, 1},
         {}},
        {"SIMPLE-CONDITION-FORMAT-ARGUMENTS",
         builtin_op::format_arguments,
         {1, 1},
         {}},
        {"TYPE-ERROR-DATUM", builtin_op::datum, {1, 1}, {}},
        {"TYPE-ERROR-EXPECTED-TYPE", builtin_op::expected_type, {1, 1}, {}},
        {"CELL-ERROR-NAME", builtin_op::name, {1, 1}, {}},
        {"ARITHMETIC-ERROR-OPERATION", builtin_op::operation, {1, 1}, {}},
        {"ARITHMETIC-ERROR-OPERANDS", builtin_op::operands, {1, 1}, {}},
        {"%RESTART-BIND", builtin_op::restart_bind, {2, 2}, {}},
        {"COMPUTE-RESTARTS", builtin_op::compute_restarts, {0, 1}, {}},
        {"FIND-RESTART", builtin_op::find_restart, {1, 2}, {}},
        {"INVOKE-RESTART", builtin_op::invoke_restart, {1, -1}, {}},
        {"RESTART-NAME", builtin_op::restart_name, {1, 1}, {}},
        {"ABORT", builtin_op::abort, {0, 1}, {}},
        {"CONTINUE", builtin_op::continue_, {0, 1}, {}},
        {"MUFFLE-WARNING", builtin_op::muffle_warning, {0, 1}, {}},
        {"STORE-VALUE", builtin_op::store_value, {1, 2}, {}},
        {"USE-VALUE", builtin_op::use_value, {1, 2}, {}},
        {"CERROR", builtin_op::cerror, {2, -1}, {}},
        {"EQUAL", builtin_op::equal, {2, 2}, {}},
        {"EQUALP", builtin_op::equalp, {2, 2}, {}},
        {"FIRST", builtin_op::first, {1, 1}, {}},
        {"SECOND", builtin_op::second, {1, 1}, {}},
        {"THIRD", builtin_op::third, {1, 1}, {}},
        {"FOURTH", builtin_op::fourth, {1, 1}, {}},
        {"FIFTH", builtin_op::fifth, {1, 1}, {}},
        {"SIXTH", builtin_op::sixth, {1, 1}, {}},
        {"SEVENTH", builtin_op::seventh, {1, 1}, {}},
        {"EIGHTH", builtin_op::eighth, {1, 1}, {}},
        {"NINTH", builtin_op::ninth, {1, 1}, {}},
        {"TENTH", builtin_op::tenth, {1, 1}, {}},
        {"REST", builtin_op::rest, {1, 1}, {}},
        {"NTH", builtin_op::nth, {2, 2}, {}},
        {"NTHCDR", builtin_op::nthcdr, {2, 2}, {}},
        {"LAST", builtin_op::last, {1, 2}, {}},
        {"LIST*", builtin_op::list_star, {1, -1}, {}},
        {"COPY-LIST", builtin_op::copy_list, {1, 1}, {}},
        {"REVERSE", builtin_op::reverse, {1, 1}, {}},
        {"NCONC", builtin_op::nconc, {0, -1}, {}},
        {"NREVERSE", builtin_op::nreverse, {1, 1}, {}},
        {"RPLACA", builtin_op::rplaca, {2, 2}, {}},
        {"RPLACD", builtin_op::rplacd, {2, 2}, {}},
        {"SUBSEQ", builtin_op::subseq, {2, 3}, {}},
        {"ELT", builtin_op::elt, {2, 2}, {}},
        {"VECTOR", builtin_op::vector_, {0, -1}, {}},
        {"VECTORP", builtin_op::vectorp, {1, 1}, {}},
        {"SIMPLE-VECTOR-P", builtin_op::simple_vector_p, {1, 1}, {}},
        {"SVREF", builtin_op::svref, {2, 2}, {}},
        {"AREF", builtin_op::aref, {2, 2}, {}},
        {"MAKE-ARRAY", builtin_op::make_array, {1, -1}, {}},
        {"%SET-ELT", builtin_op::set_elt, {3, 3}, {}},
        {"%SET-SVREF", builtin_op::set_svref, {3, 3}, {}},
        {"%SET-AREF", builtin_op::set_aref, {3, 3}, {}},
        {"%SET-CHAR", builtin_op::set_char, {3, 3}, {}},
        {"PRIN1-TO-STRING", builtin_op::prin1_to_string, {1, 1}, {}},
        {"PRINC-TO-STRING", builtin_op::princ_to_string, {1, 1}, {}},
        {"WRITE-TO-STRING", builtin_op::write_to_string, {1, -1}, {}},
        {"FORMAT", builtin_op::format_, {2, -1}, {}},
        {"MAKE-STRING-OUTPUT-STREAM",
         builtin_op::make_string_output_stream,
         {0, 0},
         {}},
        {"GET-OUTPUT-STREAM-STRING",
         builtin_op::get_output_stream_string,
         {1, 1},
         {}},
        {"WRITE-STRING", builtin_op::write_string, {1, -1}, {}},
        {"WRITE-LINE", builtin_op::write_line, {1, -1}, {}},
        {"WRITE-CHAR", builtin_op::write_char, {1, 2}, {}},
        {"TERPRI", builtin_op::terpri, {0, 1}, {}},
        {"FRESH-LINE", builtin_op::fresh_line, {0, 1}, {}},
        {"PRIN1", builtin_op::prin1, {1, 2}, {}},
        {"PRINC", builtin_op::princ, {1, 2}, {}},
        {"PRINT", builtin_op::print, {1, 2}, {}},
        {"WRITE", builtin_op::write_, {1, -1}, {}},
        {"STREAMP", builtin_op::streamp, {1, 1}, {}},
        {"OUTPUT-STREAM-P", builtin_op::output_stream_p, {1, 1}, {}},
        {"INPUT-STREAM-P", builtin_op::input_stream_p, {1, 1}, {}},
        {"OPEN-STREAM-P", builtin_op::open_stream_p, {1, 1}, {}},
        {"CLOSE", builtin_op::close, {1, -1}, {}},
        {"COPY-TREE", builtin_op::copy_tree, {1, 1}, {}},
        {"ACONS", builtin_op::acons, {3, 3}, {}},
        {"PAIRLIS", builtin_op::pairlis, {2, 3}, {}},
        {"CHARACTERP", builtin_op::characterp, {1, 1}, text_operation},
        {"STRINGP", builtin_op::stringp, {1, 1}, text_operation},
        {"STRING", builtin_op::string, {1, 1}, {}},
        {"CHAR-CODE", builtin_op::char_code, {1, 1}, text_operation},
        {"CODE-CHAR", builtin_op::code_char, {1, 1}, text_operation},
        {"CHAR-UPCASE", builtin_op::char_upcase, {1, 1}, text_operation},
        {"CHAR-DOWNCASE", builtin_op::char_downcase, {1, 1}, text_operation},
        {"UPPER-CASE-P", builtin_op::upper_case_p, {1, 1}, text_operation},
        {"LOWER-CASE-P", builtin_op::lower_case_p, {1, 1}, text_operation},
        {"ALPHA-CHAR-P", builtin_op::alpha_char_p, {1, 1}, text_operation},
        {"ALPHANUMERICP", builtin_op::alphanumericp, {1, 1}, text_operation},
        {"DIGIT-CHAR-P", builtin_op::digit_char_p, {1, 2}, text_operation},
        {"CHAR=", builtin_op::char_eq, {1, -1}, text_operation},
        {"CHAR/=", builtin_op::char_ne, {1, -1}, text_operation},
        {"CHAR<", builtin_op::char_lt, {1, -1}, text_operation},
        {"CHAR>", builtin_op::char_gt, {1, -1}, text_operation},
        {"CHAR<=", builtin_op::char_le, {1, -1}, text_operation},
        {"CHAR>=", builtin_op::char_ge, {1, -1}, text_operation},
        {"CHAR-EQUAL", builtin_op::char_equal, {1, -1}, text_operation},
        {"CHAR-NOT-EQUAL", builtin_op::char_not_equal, {1, -1}, text_operation},
        {"CHAR-LESSP", builtin_op::char_lessp, {1, -1}, text_operation},
        {"CHAR-GREATERP", builtin_op::char_greaterp, {1, -1}, text_operation},
        {"CHAR-NOT-GREATERP",
         builtin_op::char_not_greaterp,
         {1, -1},
         text_operation},
        {"CHAR-NOT-LESSP", builtin_op::char_not_lessp, {1, -1}, text_operation},
        {"CHAR", builtin_op::char_, {2, 2}, text_operation},
        {"SCHAR", builtin_op::schar, {2, 2}, text_operation},
        {"COPY-SEQ", builtin_op::copy_seq, {1, 1}, text_operation},
        {"MAKE-STRING", builtin_op::make_string, {1, -1}, {}},
        {"STRING=", builtin_op::string_eq, {2, -1}, {}},
        {"STRING/=", builtin_op::string_ne, {2, -1}, {}},
        {"STRING<", builtin_op::string_lt, {2, -1}, {}},
        {"STRING>", builtin_op::string_gt, {2, -1}, {}},
        {"STRING<=", builtin_op::string_le, {2, -1}, {}},
        {"STRING>=", builtin_op::string_ge, {2, -1}, {}},
        {"STRING-EQUAL", builtin_op::string_equal, {2, -1}, {}},
        {"STRING-NOT-EQUAL", builtin_op::string_not_equal, {2, -1}, {}},
        {"STRING-LESSP", builtin_op::string_lessp, {2, -1}, {}},
        {"STRING-GREATERP", builtin_op::string_greaterp, {2, -1}, {}},
        {"STRING-NOT-GREATERP", builtin_op::string_not_greaterp, {2, -1}, {}},
        {"STRING-NOT-LESSP", builtin_op::string_not_lessp, {2, -1}, {}},
        {"STRING-UPCASE", builtin_op::string_upcase, {1, -1}, {}},
        {"STRING-DOWNCASE", builtin_op::string_downcase, {1, -1}, {}},
        {"STRING-CAPITALIZE", builtin_op::string_capitalize, {1, -1}, {}},
        {"NSTRING-UPCASE",
         builtin_op::nstring_upcase,
         {1, -1},
         converts_in_place},
        {"NSTRING-DOWNCASE",
         builtin_op::nstring_downcase,
         {1, -1},
         converts_in_place},
        {"NSTRING-CAPITALIZE",
         builtin_op::nstring_capitalize,
         {1, -1},
         converts_in_place},
        {"FILL", builtin_op::fill, {2, -1}, {}},
        {"REPLACE", builtin_op::replace, {2, -1}, {}},
        {"CONCATENATE", builtin_op::concatenate, {1, -1}, {}},
        {"MAP", builtin_op::map_, {3, -1}, {}},
        {"MAP-INTO", builtin_op::map_into, {2, -1}, {}},
        {"STRING-TRIM", builtin_op::string_trim, {2, 2}, {}},
        {"STRING-LEFT-TRIM", builtin_op::string_left_trim, {2, 2}, {}},
        {"STRING-RIGHT-TRIM", builtin_op::string_right_trim, {2, 2}, {}},
        {"MEMBER", builtin_op::member, {2, -1}, walks_list},
        {"ASSOC", builtin_op::assoc, {2, -1}, walks_list},
        {"RASSOC", builtin_op::rassoc, {2, -1}, walks_list},
        {"MEMBER-IF", builtin_op::member_if, {2, -1}, walks_list},
        {"MEMBER-IF-NOT", builtin_op::member_if_not, {2, -1}, walks_list},
        {"ASSOC-IF", builtin_op::assoc_if, {2, -1}, walks_list},
        {"ASSOC-IF-NOT", builtin_op::assoc_if_not, {2, -1}, walks_list},
        {"RASSOC-IF", builtin_op::rassoc_if, {2, -1}, walks_list},
        {"RASSOC-IF-NOT", builtin_op::rassoc_if_not, {2, -1}, walks_list},
        {"MAPCAR", builtin_op::mapcar, {2, -1}, walks_list | maps_lists},
        {"MAPC", builtin_op::mapc, {2, -1}, walks_list | maps_lists},
        {"MAPCAN", builtin_op::mapcan, {2, -1}, walks_list | maps_lists},
        {"MAPLIST", builtin_op::maplist, {2, -1}, walks_list | maps_lists},
        {"MAPL", builtin_op::mapl, {2, -1}, walks_list | maps_lists},
        {"MAPCON", builtin_op::mapcon, {2, -1}, walks_list | maps_lists},
        {"SOME",
         builtin_op::some,
         {2, -1},
         walks_list | maps_lists | takes_sequences},
        {"EVERY",
         builtin_op::every,
         {2, -1},
         walks_list | maps_lists | takes_sequences},
        {"NOTANY",
         builtin_op::notany,
         {2, -1},
         walks_list | maps_lists | takes_sequences},
        {"NOTEVERY",
         builtin_op::notevery,
         {2, -1},
         walks_list | maps_lists | takes_sequences},
        {"REDUCE", builtin_op::reduce, {2, -1}, walks_list | takes_sequences},
        {"FIND", builtin_op::find, {2, -1}, walks_list | takes_sequences},
        {"FIND-IF", builtin_op::find_if, {2, -1}, walks_list | takes_sequences},
        {"FIND-IF-NOT",
         builtin_op::find_if_not,
         {2, -1},
         walks_list | takes_sequences},
        {"POSITION",
         builtin_op::position,
         {2, -1},
         walks_list | takes_sequences},
        {"POSITION-IF",
         builtin_op::position_if,
         {2, -1},
         walks_list | takes_sequences},
        {"POSITION-IF-NOT",
         builtin_op::position_if_not,
         {2, -1},
         walks_list | takes_sequences},
        {"COUNT", builtin_op::count, {2, -1}, walks_list | takes_sequences},
        {"COUNT-IF",
         builtin_op::count_if,
         {2, -1},
         walks_list | takes_sequences},
        {"COUNT-IF-NOT",
         builtin_op::count_if_not,
         {2, -1},
         walks_list | takes_sequences},
        {"REMOVE", builtin_op::remove, {2, -1}, walks_list | takes_sequences},
        {"REMOVE-IF",
         builtin_op::remove_if,
         {2, -1},
         walks_list | takes_sequences},
        {"REMOVE-IF-NOT",
         builtin_op::remove_if_not,
         {2, -1},
         walks_list | takes_sequences},
        {"DELETE", builtin_op::delete_, {2, -1}, walks_list | takes_sequences},
        {"DELETE-IF",
         builtin_op::delete_if,
         {2, -1},
         walks_list | takes_sequences},
        {"DELETE-IF-NOT",
         builtin_op::delete_if_not,
         {2, -1},
         walks_list | takes_sequences},
        {"SORT", builtin_op::sort, {2, -1}, walks_list},
        {"STABLE-SORT", builtin_op::stable_sort, {2, -1}, walks_list},
        {"UNION", builtin_op::union_, {2, -1}, walks_list | compares_sets},
        {"INTERSECTION",
         builtin_op::intersection,
         {2, -1},
         walks_list | compares_sets},
        {"SET-DIFFERENCE",
         builtin_op::set_difference,
         {2, -1},
         walks_list | compares_sets},
        {"SUBSETP", builtin_op::subsetp, {2, -1}, walks_list | compares_sets},
        {"ADJOIN", builtin_op::adjoin, {2, -1}, walks_list | compares_sets},
        {"SUBST", builtin_op::subst, {3, -1}, walks_list},
        {"SEARCH", builtin_op::search, {2, -1}, walks_list | takes_sequences},
        {"MISMATCH",
         builtin_op::mismatch,
         {2, -1},
         walks_list | takes_sequences},
    }};
}();

namespace detail {
/// Where each operation's row is in @ref builtins, by the operation's
/// number.
[[nodiscard]] consteval auto rows_by_operation()
    -> std::array<std::uint16_t, builtins.size()> {
    std::array<std::uint16_t, builtins.size()> rows{};
    // substrate generic algorithm: scatter, each row writes its own index
    // at its operation's number.
    std::ranges::for_each(std::views::iota(std::size_t{0}, builtins.size()),
                          [&rows](std::size_t row) {
                              rows[static_cast<std::size_t>(builtins[row].op)] =
                                  static_cast<std::uint16_t>(row);
                          });
    return rows;
}

inline constexpr auto builtin_rows = rows_by_operation();

// Every number from zero up to the number of rows is the operation of
// exactly one row, so the rows and those operations pair off.
static_assert(std::ranges::all_of(
    std::views::iota(std::size_t{0}, builtins.size()), [](std::size_t op) {
        return static_cast<std::size_t>(builtins[builtin_rows[op]].op) == op;
    }));
} // namespace detail

/// Returns the row of @p op.
/// @pre @p op has a row in @ref builtins
[[nodiscard]] constexpr auto row_of(builtin_op op) -> builtin_entry const &;

constexpr auto row_of(builtin_op op) -> builtin_entry const & {
    assert(static_cast<std::size_t>(op) < builtins.size());
    return builtins[detail::builtin_rows[static_cast<std::size_t>(op)]];
}

constexpr auto arity_of(builtin_op op) -> builtin_arity {
    return row_of(op).arity;
}

constexpr auto walks_list(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::walks_list);
}

constexpr auto maps_lists(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::maps_lists);
}

constexpr auto compares_sets(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::compares_sets);
}

constexpr auto is_numeric(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::numeric);
}

constexpr auto is_integer_function(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::integer_function);
}

constexpr auto is_float_function(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::float_function);
}

constexpr auto converts_in_place(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::converts_in_place);
}

constexpr auto takes_sequences(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::takes_sequences);
}

/// The characters every builtin's name takes in a symbol table's pool.
inline constexpr int builtin_name_chars = std::ranges::fold_left(
    builtins | std::views::transform([](builtin_entry const &entry) {
        return static_cast<int>(entry.name.size());
    }),
    0, std::plus<>{});
// 9c1c6a0d-3a34-4b0f-9b6a-0a4a9f2d5e10 end

/// The symbol table a running program resolves names against: a @ref value
/// in the value slot, a @ref function_binding in the function slot.
///
/// The macro slot holds the closure DEFMACRO made: an ordinary function of
/// the whole form and an expansion environment, called by the expander
/// through @ref machine::call. Its handle names the program's heap, which is
/// why the symbol table and the heap share an owner.
///
/// @tparam MaxSymbols   Maximum entries.
/// @tparam MaxNameChars Maximum total characters across all names.
template <int MaxSymbols, int MaxNameChars>
using symbol_table = symbol::symbol_table<value, function_binding, closure_ref,
                                          MaxSymbols, MaxNameChars>;

// feb024b9-0150-4cda-a395-00cdf2d2474c
namespace detail {

/// Puts each builtin in the function slot of its own symbol in @p symbols,
/// interning the names.
///
/// Interning a name looks for it first and then finds its place in the
/// table's name order, which is the same search made twice. A table that
/// holds nothing but the three names interned before this needs only the
/// second: the builtins' names are distinct from each other and from those
/// three, so each one is placed without being looked for. Any other table
/// takes the path that looks.
template <class SymbolTable>
[[nodiscard]] constexpr auto install_functions(SymbolTable &symbols,
                                               standard_symbols known)
    -> foundation::result<standard_symbols> {
    if (symbols.size() != 3) {
        return foundation::fold_left_short(
            builtins, known,
            [&symbols](standard_symbols installed, builtin_entry entry)
                -> foundation::result<standard_symbols> {
                return foundation::fmap(
                    [&symbols, installed, op = entry.op](symbol::symbol_id id) {
                        symbols.set_function(id, function_binding{op});
                        return installed;
                    },
                    symbol::intern_checked(symbols, entry.name));
            });
    }
    if (symbols.size() + static_cast<int>(builtins.size()) >
        symbols.capacity()) {
        return foundation::parse_error{{}, "symbol table full"};
    }
    if (symbols.name_chars_used() + builtin_name_chars >
        symbols.name_chars_capacity()) {
        return foundation::parse_error{{}, "symbol name storage full"};
    }
    std::ranges::for_each(builtins, [&symbols](builtin_entry entry) {
        symbols.set_function(symbols.intern_absent(entry.name),
                             function_binding{entry.op});
    });
    return known;
}

} // namespace detail

/// Interns `NIL`, `T` and every builtin's name into @p symbols, and puts
/// each builtin in the function slot of its own symbol. It also gives
/// `*GENSYM-COUNTER*` its first value.
///
/// Run before anything is read, for two reasons that are easy to conflate.
/// The elaborator asks the table what `NIL` and `T` are interned as, so they
/// must be there before a form mentions them; and a builtin is not a special
/// case in the call path at all — `(car x)` is a @c core_call whose callee
/// symbol happens to have one of these in its slot, so `(defun car ...)`
/// overwrites it exactly as it would overwrite any other definition.
///
/// @return `NIL` and `T`, resolved, for the machine to compare ids against.
template <class SymbolTable>
[[nodiscard]] constexpr auto install_builtins(SymbolTable &symbols)
    -> foundation::result<standard_symbols> {
    auto const counter = symbol::intern_checked(symbols, "*GENSYM-COUNTER*");
    if (!counter.has_value())
        return counter.error();
    symbols.proclaim_special(counter.value());
    if (!symbols.value(counter.value()))
        symbols.set_value(counter.value(), value{value_fixnum{0}});
    return foundation::and_then(symbol::intern_checked(symbols, "NIL"),
                                [&symbols](symbol::symbol_id nil) {
                                    return foundation::and_then(
                                        symbol::intern_checked(symbols, "T"),
                                        [&symbols, nil](symbol::symbol_id t) {
                                            return detail::install_functions(
                                                symbols,
                                                standard_symbols{nil, t});
                                        });
                                });
}
// feb024b9-0150-4cda-a395-00cdf2d2474c end

/// ANSI GENSYM: no argument, string prefix, or nonnegative fixnum suffix.
/// The implicit suffix uses and increments the dynamically bound counter.
/// Bignum counters are diagnosed until the numeric tower is executable.
template <class Args, class Heap, class Symbols>
[[nodiscard]] constexpr auto make_gensym(Args const &args, Heap const &store,
                                         Symbols &symbols)
    -> foundation::result<value>;

namespace detail {

/// Returns true if @p args holds between @p least and @p most arguments;
/// a @p most of -1 means unbounded.
template <class Args>
[[nodiscard]] constexpr auto arity_ok(Args const &args, int least, int most)
    -> bool {
    return args.size() >= least && (most < 0 || args.size() <= most);
}

/// Returns true if @p v is a cons cell.
[[nodiscard]] constexpr auto is_cons(value const &v) -> bool {
    return std::holds_alternative<value_cons>(v);
}

/// A float constant of CLHS 12.2: its name, format and IEEE 754 pattern.
struct float_constant {
    std::string_view name{};
    float_format format{};
    std::uint64_t bits{};
};

/// The float constants: the most positive and negative floats of each
/// format, the least positive and negative, normalized or not, the
/// epsilons, and PI, a double-float as SBCL's is. SHORT-FLOAT's are
/// SINGLE-FLOAT's, and LONG-FLOAT's DOUBLE-FLOAT's.
///
/// An epsilon is the least float that changes one when added to it, or
/// subtracted for a negative epsilon: with ties to even, a half unit in the
/// last place of one does not, so it is that half unit plus the least
/// increment the format can hold.
inline constexpr auto float_constants = [] {
    using enum float_format;
    constexpr std::uint64_t most_single = 0x7f7f'ffff;
    constexpr std::uint64_t most_double = 0x7fef'ffff'ffff'ffff;
    constexpr std::uint64_t normal_single = 0x0080'0000;
    constexpr std::uint64_t normal_double = 0x0010'0000'0000'0000;
    constexpr std::uint64_t sign_single = 0x8000'0000;
    constexpr std::uint64_t sign_double = 0x8000'0000'0000'0000;
    return std::array<float_constant, 33>{{
        {"MOST-POSITIVE-SHORT-FLOAT", single, most_single},
        {"MOST-POSITIVE-SINGLE-FLOAT", single, most_single},
        {"MOST-POSITIVE-DOUBLE-FLOAT", double_, most_double},
        {"MOST-POSITIVE-LONG-FLOAT", double_, most_double},
        {"MOST-NEGATIVE-SHORT-FLOAT", single, sign_single | most_single},
        {"MOST-NEGATIVE-SINGLE-FLOAT", single, sign_single | most_single},
        {"MOST-NEGATIVE-DOUBLE-FLOAT", double_, sign_double | most_double},
        {"MOST-NEGATIVE-LONG-FLOAT", double_, sign_double | most_double},
        {"LEAST-POSITIVE-SHORT-FLOAT", single, 1},
        {"LEAST-POSITIVE-SINGLE-FLOAT", single, 1},
        {"LEAST-POSITIVE-DOUBLE-FLOAT", double_, 1},
        {"LEAST-POSITIVE-LONG-FLOAT", double_, 1},
        {"LEAST-NEGATIVE-SHORT-FLOAT", single, sign_single | 1},
        {"LEAST-NEGATIVE-SINGLE-FLOAT", single, sign_single | 1},
        {"LEAST-NEGATIVE-DOUBLE-FLOAT", double_, sign_double | 1},
        {"LEAST-NEGATIVE-LONG-FLOAT", double_, sign_double | 1},
        {"LEAST-POSITIVE-NORMALIZED-SHORT-FLOAT", single, normal_single},
        {"LEAST-POSITIVE-NORMALIZED-SINGLE-FLOAT", single, normal_single},
        {"LEAST-POSITIVE-NORMALIZED-DOUBLE-FLOAT", double_, normal_double},
        {"LEAST-POSITIVE-NORMALIZED-LONG-FLOAT", double_, normal_double},
        {"LEAST-NEGATIVE-NORMALIZED-SHORT-FLOAT", single,
         sign_single | normal_single},
        {"LEAST-NEGATIVE-NORMALIZED-SINGLE-FLOAT", single,
         sign_single | normal_single},
        {"LEAST-NEGATIVE-NORMALIZED-DOUBLE-FLOAT", double_,
         sign_double | normal_double},
        {"LEAST-NEGATIVE-NORMALIZED-LONG-FLOAT", double_,
         sign_double | normal_double},
        // Two to the -24 and -25, and to the -53 and -54, each plus one
        // unit in its own last place.
        {"SHORT-FLOAT-EPSILON", single, 0x3380'0001},
        {"SINGLE-FLOAT-EPSILON", single, 0x3380'0001},
        {"DOUBLE-FLOAT-EPSILON", double_, 0x3ca0'0000'0000'0001},
        {"LONG-FLOAT-EPSILON", double_, 0x3ca0'0000'0000'0001},
        {"SHORT-FLOAT-NEGATIVE-EPSILON", single, 0x3300'0001},
        {"SINGLE-FLOAT-NEGATIVE-EPSILON", single, 0x3300'0001},
        {"DOUBLE-FLOAT-NEGATIVE-EPSILON", double_, 0x3c90'0000'0000'0001},
        {"LONG-FLOAT-NEGATIVE-EPSILON", double_, 0x3c90'0000'0000'0001},
        {"PI", double_, 0x4009'21fb'5444'2d18},
    }};
}();

/// Returns the value of the constant named @p name, if it names one of the
/// constants with no symbol of their own: MOST-POSITIVE-FIXNUM and
/// MOST-NEGATIVE-FIXNUM, the ends of the range of a C++ `int`, and the
/// float constants.
///
/// The machine asks only when a variable has no binding and no global value,
/// so the constants cost nothing until a program reads one. Installing them
/// at startup instead, as special variables with values, made every
/// compile-time test of the machine need about two and a half times the
/// memory. `cl` does not yet stop a program from assigning them, or binding
/// them (DIV-0047).
[[nodiscard]] constexpr auto unbound_constant(std::string_view name)
    -> std::optional<value> {
    if (name == "MOST-POSITIVE-FIXNUM") {
        return value{value_fixnum{std::numeric_limits<int>::max()}};
    }
    if (name == "MOST-NEGATIVE-FIXNUM") {
        return value{value_fixnum{std::numeric_limits<int>::min()}};
    }
    auto const found =
        std::ranges::find(float_constants, name, &float_constant::name);
    if (found == std::ranges::end(float_constants)) {
        return std::nullopt;
    }
    return float_value(floating::of_bits(found->format, found->bits));
}

/// Returns the half of a cons cell @p half selects, `nil` for `nil`, and a
/// diagnosed type error for anything else — which is ANSI's rule for `car`
/// and `cdr` both.
template <class Heap, class Half>
[[nodiscard]] constexpr auto cons_half(Heap const &store, value const &v,
                                       standard_symbols known, Half half)
    -> outcome {
    if (is_false(v, known)) {
        return outcome{v};
    }
    cons_ref const pair = as_cons(v);
    if (!pair.valid()) {
        return foundation::parse_error{{}, "argument must be a list"};
    }
    return outcome{half(store.cell(pair))};
}

/// Emits @p args as a fresh proper list, right to left from `nil`.
template <class Heap, class Args>
[[nodiscard]] constexpr auto make_list(Heap &store, Args const &args,
                                       standard_symbols known) -> outcome {
    return to_outcome(foundation::fold_left_short(
        args | std::views::reverse, nil_value(known),
        [&store](value tail, value const &element) {
            return store.cons(element, std::move(tail));
        }));
}

// 93f44012-3178-4d0c-8269-b3717d4c1677
/// Returns the elements of the proper list @p list as multiple values.
template <class Heap>
[[nodiscard]] constexpr auto spread_list(Heap const &store, value const &list,
                                         standard_symbols known) -> outcome {
    if (!is_false(list, known) && !is_cons(list)) {
        return foundation::parse_error{{}, "argument must be a list"};
    }
    struct spread {
        multiple_values::list elements;
        value rest;
    };
    auto const walked = foundation::fold_left_short(
        store.list(list), spread{{}, list},
        [&store](spread state,
                 value const &element) -> foundation::result<spread> {
            if (state.elements.size() >= multiple_values_limit) {
                return foundation::parse_error{{}, "too many values"};
            }
            state.elements.push_back(element);
            state.rest = store.cell(as_cons(state.rest)).cdr;
            return state;
        });
    if (!walked.has_value()) {
        return outcome{walked.error()};
    }
    if (!is_false(walked.value().rest, known)) {
        return foundation::parse_error{{},
                                       "values-list requires a proper list"};
    }
    return outcome{multiple_values{walked.value().elements, nil_value(known)}};
}
// 93f44012-3178-4d0c-8269-b3717d4c1677 end

// bf37e5a5-9c27-4beb-90e2-d56317f2754e
/// Where a walk of @p count cdrs from a list stopped: the tail reached, and
/// how many cells it passed on the way.
struct list_tail {
    value tail{};  ///< The object reached: a cons, `nil`, or a dotted tail.
    int cells = 0; ///< The cells passed.
};

/// Follows at most @p count cdrs from @p list. The walk stops early at the
/// first tail that is not a cons, so the result says both where it ended
/// and whether it got as far as asked.
template <class Heap>
[[nodiscard]] constexpr auto follow_cdrs(Heap const &store, value const &list,
                                         int count) -> list_tail {
    return std::ranges::fold_left(
        store.list(list) | std::views::take(count), list_tail{list, 0},
        [&store](list_tail state, value const &) {
            return list_tail{store.cell(as_cons(state.tail)).cdr,
                             state.cells + 1};
        });
}

/// Returns where the list @p list ends: every cell passed, and the final
/// cdr, which is `nil` for a proper list.
template <class Heap>
[[nodiscard]] constexpr auto list_end(Heap const &store, value const &list)
    -> list_tail {
    return follow_cdrs(store, list, std::numeric_limits<int>::max());
}

/// NTHCDR: the tail @p count cdrs down @p list. Running off a proper list
/// gives `nil`; running into a dotted tail before the count is spent is an
/// error.
template <class Heap>
[[nodiscard]] constexpr auto nth_tail(Heap const &store, value const &list,
                                      int count, standard_symbols known)
    -> foundation::result<value> {
    if (!is_false(list, known) && !is_cons(list)) {
        return foundation::parse_error{{}, "argument must be a list"};
    }
    list_tail const reached = follow_cdrs(store, list, count);
    if (reached.cells < count && !is_false(reached.tail, known)) {
        return foundation::parse_error{{}, "argument must be a proper list"};
    }
    return reached.cells < count ? nil_value(known) : reached.tail;
}

/// Builds a fresh list of @p elements, in order, ending in @p tail.
///
/// The cells are made front to back and each is linked to the next as it
/// is made, so the copy costs one cell per element and nothing more.
template <class Heap, class Elements>
[[nodiscard]] constexpr auto build_list(Heap &store, Elements &&elements,
                                        value tail, standard_symbols known)
    -> foundation::result<value> {
    struct building {
        value head;
        cons_ref last;
    };
    return foundation::fmap(
        [&store, tail](building const &built) {
            if (built.last.valid()) {
                store.set_cdr(built.last, tail);
                return built.head;
            }
            return tail;
        },
        foundation::fold_left_short(
            std::forward<Elements>(elements),
            building{nil_value(known), cons_ref{}},
            [&store, known](building state, value const &element)
                -> foundation::result<building> {
                return foundation::fmap(
                    [&store, state](value const &cell) {
                        if (state.last.valid()) {
                            store.set_cdr(state.last, cell);
                            return building{state.head, as_cons(cell)};
                        }
                        return building{cell, as_cons(cell)};
                    },
                    store.cons(element, nil_value(known)));
            }));
}

/// Returns a fixnum argument that is at least zero, or nothing.
[[nodiscard]] constexpr auto as_index(value const &v) -> std::optional<int> {
    auto const *number = std::get_if<value_fixnum>(&v);
    if (number == nullptr || number->value < 0) {
        return std::nullopt;
    }
    return number->value;
}

/// Returns the last cons of the list @p list, which must be a cons.
template <class Heap>
[[nodiscard]] constexpr auto last_cell(Heap const &store, value const &list)
    -> cons_ref {
    int const cells = list_end(store, list).cells;
    return as_cons(follow_cdrs(store, list, cells - 1).tail);
}

/// NREVERSE: reverses the proper list @p list by turning each cell's cdr
/// around, so it makes no cell.
template <class Heap>
[[nodiscard]] constexpr auto reverse_in_place(Heap &store, value const &list,
                                              standard_symbols known) -> value {
    struct reversing {
        value reversed;
        value rest;
    };
    reversing state{nil_value(known), list};
    // The trampoline's bound is never reached: each step turns one cell.
    (void)foundation::trampoline(state, list_end(store, list).cells + 1,
                                 [&store](reversing &at) {
                                     if (!is_cons(at.rest)) {
                                         return foundation::step_status::done;
                                     }
                                     cons_ref const cell = as_cons(at.rest);
                                     value const next = store.cell(cell).cdr;
                                     store.set_cdr(cell, at.reversed);
                                     at.reversed = at.rest;
                                     at.rest = next;
                                     return foundation::step_status::running;
                                 });
    return state.reversed;
}

/// COPY-TREE: copies every cons reachable from @p tree through cars and
/// cdrs.
///
/// The copy is made breadth first without a stack. Each new cell starts as
/// a copy of the original cell, so its halves still point into the
/// original; the cells made by this copy are numbered consecutively in the
/// heap, and a scan along them replaces each half that is a cons with a
/// fresh copy of it, which the scan reaches in its turn. Nothing else
/// makes a cell while the scan runs, so the cells from the root to the
/// newest are exactly the cells still to fix.
template <class Heap>
[[nodiscard]] constexpr auto copy_tree(Heap &store, value const &tree)
    -> foundation::result<value> {
    auto const copy_cell = [&store](value const &original) {
        cons_cell const cell = store.cell(as_cons(original));
        return store.cons(cell.car, cell.cdr);
    };
    if (!is_cons(tree)) {
        return tree;
    }
    auto const root = copy_cell(tree);
    if (!root.has_value()) {
        return root;
    }
    struct copying {
        int next;
        int newest;
        std::optional<foundation::parse_error> failed;
    };
    copying state{as_cons(root.value()).index, as_cons(root.value()).index,
                  std::nullopt};
    // Replaces one half of a new cell with a copy of it, if it is a cons.
    auto const copy_half =
        [&copy_cell](copying &at, value const &half) -> std::optional<value> {
        if (!is_cons(half)) {
            return half;
        }
        auto const made = copy_cell(half);
        if (!made.has_value()) {
            at.failed = made.error();
            return std::nullopt;
        }
        at.newest = as_cons(made.value()).index;
        return made.value();
    };
    auto const ran =
        foundation::trampoline(state, std::numeric_limits<int>::max(),
                               [&store, &copy_half](copying &at) {
                                   if (at.next > at.newest) {
                                       return foundation::step_status::done;
                                   }
                                   cons_ref const cell{at.next};
                                   cons_cell const original = store.cell(cell);
                                   auto const car = copy_half(at, original.car);
                                   if (!car) {
                                       return foundation::step_status::done;
                                   }
                                   store.set_car(cell, *car);
                                   auto const cdr = copy_half(at, original.cdr);
                                   if (!cdr) {
                                       return foundation::step_status::done;
                                   }
                                   store.set_cdr(cell, *cdr);
                                   ++at.next;
                                   return foundation::step_status::running;
                               });
    if (state.failed) {
        return *state.failed;
    }
    if (!ran.has_value()) {
        return ran.error();
    }
    return root.value();
}

/// Returns the number of elements of @p sequence: a string's characters,
/// a vector's elements, or a list's cells.
template <class Heap>
[[nodiscard]] constexpr auto sequence_length(Heap const &store,
                                             value const &sequence) -> int {
    if (auto const *text = std::get_if<value_string>(&sequence)) {
        return text->ref.length;
    }
    if (auto const *vector = std::get_if<value_vector>(&sequence)) {
        return store.vector_length(*vector);
    }
    return list_end(store, sequence).cells;
}

// d69a301a-9c24-4fe1-85e6-fb8db1eb2121
/// Returns true if @p v is a vector or a string, the vectors there are.
[[nodiscard]] constexpr auto is_vector(value const &v) -> bool {
    return std::holds_alternative<value_vector>(v) ||
           std::holds_alternative<value_string>(v);
}

/// Returns true if @p v is a list or a vector, the two kinds of sequence.
[[nodiscard]] constexpr auto is_sequence(value const &v, standard_symbols known)
    -> bool {
    return is_false(v, known) || is_cons(v) || is_vector(v);
}

/// Returns the list a list operation reads for @p sequence: a vector's own
/// list of elements, or @p sequence itself. The result is read, never
/// handed on: a vector's list belongs to the vector.
template <class Heap>
[[nodiscard]] constexpr auto listed(Heap const &store, value const &sequence)
    -> value const & {
    if (auto const *vector = std::get_if<value_vector>(&sequence)) {
        return store.vector_contents(*vector);
    }
    return sequence;
}

/// Makes a fresh vector of @p elements, in order.
template <class Heap, class Elements>
[[nodiscard]] constexpr auto make_vector_of(Heap &store, Elements &&elements,
                                            standard_symbols known) -> outcome {
    auto const list = build_list(store, std::forward<Elements>(elements),
                                 nil_value(known), known);
    if (!list.has_value()) {
        return to_outcome(list);
    }
    return to_outcome(store.make_vector(list.value()));
}

/// Makes a fresh vector of the elements of the vector @p vector in reverse
/// order.
template <class Heap>
[[nodiscard]] constexpr auto reversed_vector(Heap &store, value_vector vector,
                                             standard_symbols known)
    -> outcome {
    auto const backwards = foundation::fold_left_short(
        store.list(store.vector_contents(vector)), nil_value(known),
        [&store](value reversed, value const &element) {
            return store.cons(element, std::move(reversed));
        });
    if (!backwards.has_value()) {
        return to_outcome(backwards);
    }
    return to_outcome(store.make_vector(backwards.value()));
}
// d69a301a-9c24-4fe1-85e6-fb8db1eb2121 end

/// Makes a string of the characters of @p text in reverse order.
template <class Heap>
[[nodiscard]] constexpr auto reversed_string(Heap &store, value_string text)
    -> outcome {
    return to_outcome(
        store.make_string(store.string(text.ref) | std::views::reverse));
}

/// SUBSEQ's bounds on @p args, when they are good: the start, and the end,
/// which defaults to the length of the sequence.
template <class Heap, class Args>
[[nodiscard]] constexpr auto subseq_bounds(Heap const &store, Args const &args,
                                           standard_symbols known)
    -> std::optional<std::pair<int, int>> {
    int const length = sequence_length(store, args[0]);
    auto const start = as_index(args[1]);
    bool const to_end = args.size() < 3 || is_false(args[2], known);
    auto const end = to_end ? std::optional<int>{length} : as_index(args[2]);
    if (!start || !end || *end > length || *start > *end) {
        return std::nullopt;
    }
    return std::pair{*start, *end};
}

/// The list operations that call no function of the program's: each walks
/// its argument once with the heap's list view.
template <class Heap, class Args>
[[nodiscard]] constexpr auto apply_list_operation(builtin_op op,
                                                  Args const &args, Heap &store,
                                                  standard_symbols known)
    -> outcome {
    int const ordinal =
        static_cast<int>(op) - static_cast<int>(builtin_op::first);
    if (ordinal >= 0 && ordinal < 10) {
        auto const tail = nth_tail(store, args[0], ordinal, known);
        if (!tail.has_value()) {
            return to_outcome(tail);
        }
        return cons_half(store, tail.value(), known,
                         [](cons_cell const &c) { return c.car; });
    }
    switch (op) {
    case builtin_op::rest:
        return cons_half(store, args[0], known,
                         [](cons_cell const &c) { return c.cdr; });
    case builtin_op::nth:
    case builtin_op::nthcdr: {
        auto const count = as_index(args[0]);
        if (!count) {
            return foundation::parse_error{
                {}, "index must be a nonnegative integer"};
        }
        auto const tail = nth_tail(store, args[1], *count, known);
        if (op == builtin_op::nthcdr || !tail.has_value()) {
            return to_outcome(tail);
        }
        return cons_half(store, tail.value(), known,
                         [](cons_cell const &c) { return c.car; });
    }
    case builtin_op::last: {
        auto const count =
            args.size() > 1 ? as_index(args[1]) : std::optional<int>{1};
        if (!count) {
            return foundation::parse_error{
                {}, "count must be a nonnegative integer"};
        }
        if (!is_false(args[0], known) && !is_cons(args[0])) {
            return foundation::parse_error{{}, "argument must be a list"};
        }
        int const cells = list_end(store, args[0]).cells;
        return outcome{
            follow_cdrs(store, args[0], std::max(cells - *count, 0)).tail};
    }
    case builtin_op::list_star:
        return to_outcome(build_list(store,
                                     args | std::views::take(args.size() - 1),
                                     args[args.size() - 1], known));
    case builtin_op::copy_list:
    case builtin_op::reverse: {
        auto const *text = std::get_if<value_string>(&args[0]);
        if (op == builtin_op::reverse && text != nullptr) {
            return reversed_string(store, *text);
        }
        auto const *vector = std::get_if<value_vector>(&args[0]);
        if (op == builtin_op::reverse && vector != nullptr) {
            return reversed_vector(store, *vector, known);
        }
        if (!is_false(args[0], known) && !is_cons(args[0])) {
            return foundation::parse_error{{}, "argument must be a list"};
        }
        value const tail = list_end(store, args[0]).tail;
        if (op == builtin_op::copy_list) {
            return to_outcome(
                build_list(store, store.list(args[0]), tail, known));
        }
        if (!is_false(tail, known)) {
            return foundation::parse_error{{},
                                           "argument must be a proper list"};
        }
        return to_outcome(foundation::fold_left_short(
            store.list(args[0]), nil_value(known),
            [&store](value reversed, value const &element) {
                return store.cons(element, std::move(reversed));
            }));
    }
    case builtin_op::nconc: {
        // Each argument but the last must be a list. Each one replaces the
        // final cdr of the last nonempty list before it, so a `nil` between
        // two lists is overwritten by the next.
        auto const lists =
            args | std::views::take(std::max(args.size() - 1, 0));
        if (!std::ranges::all_of(lists, [known](value const &list) {
                return is_false(list, known) || is_cons(list);
            })) {
            return foundation::parse_error{{}, "argument must be a list"};
        }
        struct joining {
            value head;
            cons_ref last;
        };
        return outcome{
            std::ranges::fold_left(args, joining{nil_value(known), cons_ref{}},
                                   [&store](joining state, value const &next) {
                                       if (state.last.valid()) {
                                           store.set_cdr(state.last, next);
                                       } else {
                                           state.head = next;
                                       }
                                       if (is_cons(next)) {
                                           state.last = last_cell(store, next);
                                       }
                                       return state;
                                   })
                .head};
    }
    case builtin_op::nreverse:
        // A string reverses its own characters, and a vector relinks its
        // own list of elements, so each keeps its identity and its storage.
        if (auto const *text = std::get_if<value_string>(&args[0])) {
            std::ranges::reverse(store.characters(text->ref));
            return outcome{args[0]};
        }
        if (auto const *vector = std::get_if<value_vector>(&args[0])) {
            value const elements = store.vector_contents(*vector);
            store.set_vector_contents(*vector,
                                      reverse_in_place(store, elements, known));
            return outcome{args[0]};
        }
        if (!is_false(args[0], known) && !is_cons(args[0])) {
            return foundation::parse_error{{}, "argument must be a list"};
        }
        if (!is_false(list_end(store, args[0]).tail, known)) {
            return foundation::parse_error{{},
                                           "argument must be a proper list"};
        }
        return outcome{reverse_in_place(store, args[0], known)};
    case builtin_op::rplaca:
    case builtin_op::rplacd: {
        cons_ref const cell = as_cons(args[0]);
        if (!cell.valid()) {
            return foundation::parse_error{{}, "argument must be a cons"};
        }
        if (op == builtin_op::rplaca) {
            store.set_car(cell, args[1]);
        } else {
            store.set_cdr(cell, args[1]);
        }
        return outcome{args[0]};
    }
    case builtin_op::subseq: {
        if (!is_sequence(args[0], known)) {
            return foundation::parse_error{{}, "argument must be a sequence"};
        }
        auto const bounds = subseq_bounds(store, args, known);
        if (!bounds) {
            return foundation::parse_error{{}, "bounding index out of range"};
        }
        auto const [start, end] = *bounds;
        if (auto const *text = std::get_if<value_string>(&args[0])) {
            return to_outcome(store.make_string(
                store.string(text->ref).substr(start, end - start)));
        }
        auto const elements =
            store.list(follow_cdrs(store, listed(store, args[0]), start).tail) |
            std::views::take(end - start);
        if (std::holds_alternative<value_vector>(args[0])) {
            return make_vector_of(store, elements, known);
        }
        return to_outcome(build_list(store, elements, nil_value(known), known));
    }
    case builtin_op::elt: {
        if (!is_sequence(args[0], known)) {
            return foundation::parse_error{{}, "argument must be a sequence"};
        }
        auto const index = as_index(args[1]);
        if (!index || *index >= sequence_length(store, args[0])) {
            return foundation::parse_error{{}, "sequence index out of range"};
        }
        if (auto const *text = std::get_if<value_string>(&args[0])) {
            return outcome{
                value{value_character{store.string(text->ref)[*index]}}};
        }
        return outcome{
            store
                .cell(as_cons(
                    follow_cdrs(store, listed(store, args[0]), *index).tail))
                .car};
    }
    case builtin_op::vector_:
        return make_vector_of(store, args, known);
    case builtin_op::vectorp:
        return outcome{boolean_value(is_vector(args[0]), known)};
    case builtin_op::simple_vector_p:
        return outcome{boolean_value(
            std::holds_alternative<value_vector>(args[0]), known)};
    case builtin_op::svref:
    case builtin_op::aref: {
        bool const simple = std::holds_alternative<value_vector>(args[0]);
        if (op == builtin_op::svref ? !simple : !is_vector(args[0])) {
            return foundation::parse_error{{}, "argument must be a vector"};
        }
        auto const index = as_index(args[1]);
        if (!index || *index >= sequence_length(store, args[0])) {
            return foundation::parse_error{{}, "array index out of range"};
        }
        return apply_list_operation(builtin_op::elt, args, store, known);
    }
    case builtin_op::copy_tree:
        return to_outcome(copy_tree(store, args[0]));
    case builtin_op::acons:
        return to_outcome(foundation::and_then(
            store.cons(args[0], args[1]), [&store, &args](value const &pair) {
                return store.cons(pair, args[2]);
            }));
    case builtin_op::pairlis: {
        bool const lists = std::ranges::all_of(
            args | std::views::take(2), [known](value const &list) {
                return is_false(list, known) || is_cons(list);
            });
        if (!lists) {
            return foundation::parse_error{{}, "argument must be a list"};
        }
        list_tail const keys = list_end(store, args[0]);
        list_tail const data = list_end(store, args[1]);
        if (!is_false(keys.tail, known) || !is_false(data.tail, known)) {
            return foundation::parse_error{{},
                                           "argument must be a proper list"};
        }
        if (keys.cells != data.cells) {
            return foundation::parse_error{
                {}, "pairlis: the keys and data differ in length"};
        }
        // Each new pair goes on the front, so the last key comes first, as
        // in SBCL; ANSI leaves the order to the implementation.
        return to_outcome(foundation::fold_left_short(
            std::views::zip(store.list(args[0]), store.list(args[1])),
            args.size() > 2 ? args[2] : nil_value(known),
            [&store](value alist,
                     auto const &pair) -> foundation::result<value> {
                auto const &[key, datum] = pair;
                return foundation::and_then(
                    store.cons(key, datum),
                    [&store, &alist](value const &made) {
                        return store.cons(made, alist);
                    });
            }));
    }
    default:
        break;
    }
    return foundation::parse_error{{}, "not a list operation"};
}
// bf37e5a5-9c27-4beb-90e2-d56317f2754e end

// 1ff49ac6-fc5b-4c9b-89db-bc86919ce612
/// An integer wider than a fixnum, in which a fixnum result is computed
/// before it is checked to fit. The product of two fixnums fits in it, so
/// no step of the arithmetic below can overflow it.
using wide_integer = long long;

/// Returns @p n as a fixnum, or an error if it is outside the fixnum range.
///
/// The check is made on the wide result, so a result too large for a fixnum
/// is never computed in `int`: there is no overflow to be undefined, in a
/// constant evaluation or at run time.
[[nodiscard]] constexpr auto checked_fixnum(wide_integer n)
    -> foundation::result<int> {
    if (n < std::numeric_limits<int>::min() ||
        n > std::numeric_limits<int>::max()) {
        return foundation::parse_error{
            {}, "integer overflow: the result is outside the fixnum range"};
    }
    return static_cast<int>(n);
}

/// Returns the magnitude of @p n. `std::abs` is not usable in a constant
/// evaluation; a wide integer's magnitude never overflows, since every
/// argument is a fixnum or a product of two.
[[nodiscard]] constexpr auto magnitude(wide_integer n) -> wide_integer {
    return n < 0 ? -n : n;
}

/// Folds @p numbers with @p combine from @p init, checking each partial
/// result against the fixnum range.
template <class Numbers, class Combine>
[[nodiscard]] constexpr auto checked_fold(Numbers const &numbers, int init,
                                          Combine combine)
    -> foundation::result<int> {
    return foundation::fold_left_short(
        numbers, init, [combine](int so_far, int n) {
            return checked_fixnum(
                combine(wide_integer{so_far}, wide_integer{n}));
        });
}

/// The two values of an integer division: the quotient, rounded, and the
/// remainder that goes with it.
struct integer_division {
    int quotient = 0;  ///< The rounded quotient.
    int remainder = 0; ///< `number` less `quotient` times `divisor`.
};

/// Divides @p number by @p divisor, rounding the quotient as @p how says.
///
/// C++ division truncates, so TRUNCATE is the C++ answer and the others
/// adjust it. FLOOR moves a quotient down when the remainder and the divisor
/// differ in sign, and CEILING moves it up when they agree. ROUND starts from
/// FLOOR, whose remainder has the divisor's sign, and moves up when twice the
/// remainder is past the divisor, or reaches it and the quotient is odd. The
/// remainder never leaves the fixnum range; the quotient can, as the
/// smallest fixnum divided by -1 does.
[[nodiscard]] constexpr auto divide_rounding(rounding how, int number,
                                             int divisor)
    -> foundation::result<integer_division> {
    if (divisor == 0) {
        return foundation::parse_error{{}, "division by zero"};
    }
    wide_integer const d = divisor;
    wide_integer quotient = wide_integer{number} / d;
    wide_integer remainder = wide_integer{number} % d;
    bool const signs_differ = remainder != 0 && (remainder < 0) != (d < 0);
    bool const signs_agree = remainder != 0 && (remainder < 0) == (d < 0);
    if ((how == rounding::floor || how == rounding::round) && signs_differ) {
        --quotient;
        remainder += d;
    }
    if (how == rounding::ceiling && signs_agree) {
        ++quotient;
        remainder -= d;
    }
    if (how == rounding::round) {
        wide_integer const twice = magnitude(2 * remainder);
        if (twice > magnitude(d) ||
            (twice == magnitude(d) && quotient % 2 != 0)) {
            ++quotient;
            remainder -= d;
        }
    }
    return foundation::fmap(
        [remainder](int q) {
            return integer_division{q, static_cast<int>(remainder)};
        },
        checked_fixnum(quotient));
}

/// Divides @p number by @p divisor exactly, as `/` does for integers.
///
/// A quotient that is not an integer is a ratio, which this fast path does
/// not make, so it is an error here, and the caller computes the quotient
/// again with rationals. The caller has already found any zero divisor.
[[nodiscard]] constexpr auto divide_exactly(int number, int divisor)
    -> foundation::result<int> {
    if (wide_integer{number} % divisor != 0) {
        return foundation::parse_error{{}, "the quotient is a ratio"};
    }
    return checked_fixnum(wide_integer{number} / wide_integer{divisor});
}

/// Returns an integer result as the outcome of a call.
[[nodiscard]] constexpr auto fixnum_outcome(foundation::result<int> const &n)
    -> outcome {
    return to_outcome(
        foundation::fmap([](int k) { return value{value_fixnum{k}}; }, n));
}

/// Returns true if @p v is the fixnum zero.
[[nodiscard]] constexpr auto is_zero(value const &v) -> bool {
    auto const *number = std::get_if<value_fixnum>(&v);
    return number != nullptr && number->value == 0;
}

/// Returns true if one of the divisors in @p args, the arguments to `/`
/// or to one of FLOOR through REM, is zero.
///
/// `/` of one argument divides one by it, so its one argument is its
/// divisor; otherwise the divisors are every argument after the first.
template <class Args>
[[nodiscard]] constexpr auto divides_by_zero(builtin_op op, Args const &args)
    -> bool {
    if (op == builtin_op::divide && args.size() == 1) {
        return is_zero(args[0]);
    }
    return std::ranges::any_of(args | std::views::drop(1), is_zero);
}

/// Applies FLOOR, CEILING, TRUNCATE or ROUND, which return the quotient and
/// the remainder, or MOD or REM, which return the remainder alone.
template <class Numbers>
[[nodiscard]] constexpr auto apply_division(builtin_op op, rounding how,
                                            Numbers const &numbers,
                                            standard_symbols known) -> outcome {
    int const divisor = std::ranges::size(numbers) > 1 ? numbers[1] : 1;
    auto const divided = divide_rounding(how, numbers.front(), divisor);
    if (!divided.has_value()) {
        return outcome{divided.error()};
    }
    auto const [quotient, remainder] = divided.value();
    if (op == builtin_op::mod || op == builtin_op::rem) {
        return outcome{value{value_fixnum{remainder}}};
    }
    std::array const both{value{value_fixnum{quotient}},
                          value{value_fixnum{remainder}}};
    multiple_values::list all;
    all.append_range(both);
    return outcome{multiple_values{all, nil_value(known)}};
}

/// Applies an arithmetic, comparison or predicate operation to @p args,
/// which are all fixnums, without allocating.
///
/// This is the fast path. Each result is computed in @ref wide_integer and
/// checked before it becomes a fixnum, and a result that is not a fixnum is
/// an error here: the caller then computes it again with bignums, which
/// gives the answer, or the error that is the answer.
template <class Args>
[[nodiscard]] constexpr auto apply_fixnum(builtin_op op, Args const &args,
                                          standard_symbols known) -> outcome {
    auto const numbers = args | std::views::transform([](value const &v) {
                             return std::get<value_fixnum>(v).value;
                         });
    // Ordering is "no adjacent pair out of order", which is n-ary in ANSI
    // and reads as one algorithm rather than a chain of special cases.
    auto const ordered = [&numbers](auto violation) {
        return std::ranges::adjacent_find(numbers, violation) ==
               std::ranges::end(numbers);
    };
    auto const truth = [known](bool holds) {
        return outcome{boolean_value(holds, known)};
    };
    if (auto const how = rounding_of(op)) {
        return apply_division(op, *how, numbers, known);
    }
    // Only + and * take no arguments; every other operation has a first.
    if (op == builtin_op::add) {
        return fixnum_outcome(checked_fold(numbers, 0, std::plus<>{}));
    }
    if (op == builtin_op::multiply) {
        return fixnum_outcome(checked_fold(numbers, 1, std::multiplies<>{}));
    }
    int const first = numbers.front();
    switch (op) {
    case builtin_op::subtract:
        if (args.size() == 1) {
            return fixnum_outcome(checked_fixnum(-wide_integer{first}));
        }
        return fixnum_outcome(
            checked_fold(numbers | std::views::drop(1), first, std::minus<>{}));
    case builtin_op::divide:
        if (divides_by_zero(op, args)) {
            return foundation::parse_error{{}, "division by zero"};
        }
        if (args.size() == 1) {
            return fixnum_outcome(divide_exactly(1, first));
        }
        return fixnum_outcome(foundation::fold_left_short(
            numbers | std::views::drop(1), first, divide_exactly));
    case builtin_op::one_plus:
        return fixnum_outcome(checked_fixnum(wide_integer{first} + 1));
    case builtin_op::one_minus:
        return fixnum_outcome(checked_fixnum(wide_integer{first} - 1));
    case builtin_op::abs:
        return fixnum_outcome(checked_fixnum(magnitude(wide_integer{first})));
    case builtin_op::min:
        return outcome{value{value_fixnum{std::ranges::min(numbers)}}};
    case builtin_op::max:
        return outcome{value{value_fixnum{std::ranges::max(numbers)}}};
    case builtin_op::zerop:
        return truth(first == 0);
    case builtin_op::plusp:
        return truth(first > 0);
    case builtin_op::minusp:
        return truth(first < 0);
    case builtin_op::evenp:
        return truth(first % 2 == 0);
    case builtin_op::oddp:
        return truth(first % 2 != 0);
    case builtin_op::numeric_equal:
        return truth(ordered(std::ranges::not_equal_to{}));
    case builtin_op::less:
        return truth(ordered(std::ranges::greater_equal{}));
    case builtin_op::greater:
        return truth(ordered(std::ranges::less_equal{}));
    case builtin_op::less_equal:
        return truth(ordered(std::ranges::greater{}));
    case builtin_op::greater_equal:
        return truth(ordered(std::ranges::less{}));
    case builtin_op::not_equal:
        // `/=` holds when no two arguments are equal, adjacent or not: each
        // number is looked for among the numbers after it.
        return truth(std::ranges::none_of(
            std::views::enumerate(numbers), [&numbers](auto const &indexed) {
                auto const &[position, n] = indexed;
                return std::ranges::contains(
                    numbers | std::views::drop(position + 1), n);
            }));
    default:
        break;
    }
    return foundation::parse_error{{}, "not a numeric operation"};
}
// 1ff49ac6-fc5b-4c9b-89db-bc86919ce612 end

// d9f29b5e-fcb0-4f9a-8071-dee5f907d22f
/// Divides @p number by @p divisor, rounding the quotient as @p how says,
/// as @ref divide_rounding does for fixnums and by the same adjustments.
[[nodiscard]] constexpr auto divide_rounding_integer(rounding how,
                                                     bignum const &number,
                                                     bignum const &divisor)
    -> foundation::result<std::pair<bignum, bignum>> {
    if (divisor.is_zero()) {
        return foundation::parse_error{{}, "division by zero"};
    }
    auto [quotient, remainder] = truncate_divide(number, divisor);
    bool const signs_differ =
        !remainder.is_zero() && remainder.negative() != divisor.negative();
    bool const signs_agree =
        !remainder.is_zero() && remainder.negative() == divisor.negative();
    if ((how == rounding::floor || how == rounding::round) && signs_differ) {
        quotient = quotient - bignum{1};
        remainder = remainder + divisor;
    }
    if (how == rounding::ceiling && signs_agree) {
        quotient = quotient + bignum{1};
        remainder = remainder - divisor;
    }
    if (how == rounding::round) {
        auto const size = [](bignum const &n) { return n.negative() ? -n : n; };
        auto const twice = size(remainder + remainder);
        auto const whole = size(divisor);
        if (twice > whole || (twice == whole && quotient.is_odd())) {
            quotient = quotient + bignum{1};
            remainder = remainder - divisor;
        }
    }
    return std::pair{std::move(quotient), std::move(remainder)};
}

/// Divides @p number by @p divisor, rounding the quotient as @p how says, and
/// returns the quotient, an integer, and the remainder, a rational.
///
/// The quotient is that of the integers the two rationals' cross products
/// are, rounded as @ref divide_rounding_integer rounds, and the remainder
/// is what is left of @p number: number - quotient * divisor.
/// @pre !divisor.is_zero()
[[nodiscard]] constexpr auto divide_rounding_rational(rounding how,
                                                      rational const &number,
                                                      rational const &divisor)
    -> std::pair<bignum, rational> {
    auto quotient =
        divide_rounding_integer(how, number.numerator() * divisor.denominator(),
                                number.denominator() * divisor.numerator())
            .value()
            .first;
    auto remainder = number - rational{quotient} * divisor;
    return {std::move(quotient), std::move(remainder)};
}

/// Applies an arithmetic, comparison or predicate operation to @p args,
/// which are all rationals, at least one of them a ratio or the operation
/// `/`, computing with @ref rational.
///
/// A result whose denominator is one is an integer, and any other is a
/// ratio in @p store. EVENP and ODDP are not here: they take integers, and
/// the caller has turned a ratio away.
template <class Args, class Heap>
[[nodiscard]] constexpr auto apply_rational(builtin_op op, Args const &args,
                                            Heap &store, standard_symbols known)
    -> outcome {
    auto const numbers = args | std::views::transform([&store](value const &v) {
                             return rational_of(v, store);
                         }) |
                         std::ranges::to<std::vector>();
    auto const ordered = [&numbers](auto violation) {
        return std::ranges::adjacent_find(numbers, violation) ==
               std::ranges::end(numbers);
    };
    auto const truth = [known](bool holds) {
        return outcome{boolean_value(holds, known)};
    };
    auto const answer = [&store](rational const &r) {
        return to_outcome(rational_value(r, store));
    };
    rational const one{bignum{1}};
    if (auto const how = rounding_of(op)) {
        if (divides_by_zero(op, args)) {
            return foundation::parse_error{{}, "division by zero"};
        }
        auto const [quotient, remainder] = divide_rounding_rational(
            *how, numbers.front(), numbers.size() > 1 ? numbers[1] : one);
        auto const kept = rational_value(remainder, store);
        if (op == builtin_op::mod || op == builtin_op::rem ||
            !kept.has_value()) {
            return to_outcome(kept);
        }
        auto const rounded = integer_value(quotient, store);
        if (!rounded.has_value()) {
            return outcome{rounded.error()};
        }
        std::array const both{rounded.value(), kept.value()};
        multiple_values::list all;
        all.append_range(both);
        return outcome{multiple_values{all, nil_value(known)}};
    }
    // Only + and * take no arguments; every other operation has a first.
    if (op == builtin_op::add) {
        return answer(
            std::ranges::fold_left(numbers, rational{}, std::plus<>{}));
    }
    if (op == builtin_op::multiply) {
        return answer(
            std::ranges::fold_left(numbers, one, std::multiplies<>{}));
    }
    auto const &first = numbers.front();
    switch (op) {
    case builtin_op::subtract:
        if (numbers.size() == 1) {
            return answer(-first);
        }
        return answer(std::ranges::fold_left(numbers | std::views::drop(1),
                                             first, std::minus<>{}));
    case builtin_op::divide:
        if (divides_by_zero(op, args)) {
            return foundation::parse_error{{}, "division by zero"};
        }
        if (numbers.size() == 1) {
            return answer(one / first);
        }
        return answer(std::ranges::fold_left(numbers | std::views::drop(1),
                                             first, std::divides<>{}));
    case builtin_op::one_plus:
        return answer(first + one);
    case builtin_op::one_minus:
        return answer(first - one);
    case builtin_op::abs:
        return answer(first.negative() ? -first : first);
    case builtin_op::min:
        return answer(std::ranges::min(numbers));
    case builtin_op::max:
        return answer(std::ranges::max(numbers));
    case builtin_op::zerop:
        return truth(first.is_zero());
    case builtin_op::plusp:
        return truth(!first.is_zero() && !first.negative());
    case builtin_op::minusp:
        return truth(first.negative());
    case builtin_op::numeric_equal:
        return truth(ordered(std::ranges::not_equal_to{}));
    case builtin_op::less:
        return truth(ordered(std::ranges::greater_equal{}));
    case builtin_op::greater:
        return truth(ordered(std::ranges::less_equal{}));
    case builtin_op::less_equal:
        return truth(ordered(std::ranges::greater{}));
    case builtin_op::greater_equal:
        return truth(ordered(std::ranges::less{}));
    case builtin_op::not_equal:
        return truth(std::ranges::none_of(
            std::views::enumerate(numbers), [&numbers](auto const &indexed) {
                auto const &[position, n] = indexed;
                return std::ranges::contains(
                    numbers | std::views::drop(position + 1), n);
            }));
    default:
        break;
    }
    return foundation::parse_error{{}, "not a numeric operation"};
}

/// Applies an arithmetic, comparison or predicate operation to @p args,
/// which are all integers, computing with bignums.
///
/// Every operation has its answer here, for integers of any size. A result
/// in the fixnum range is a fixnum, and any other is a bignum in @p store.
template <class Args, class Heap>
[[nodiscard]] constexpr auto apply_integer(builtin_op op, Args const &args,
                                           Heap &store, standard_symbols known)
    -> outcome {
    auto const numbers = args | std::views::transform([&store](value const &v) {
                             return integer_of(v, store);
                         }) |
                         std::ranges::to<std::vector>();
    auto const ordered = [&numbers](auto violation) {
        return std::ranges::adjacent_find(numbers, violation) ==
               std::ranges::end(numbers);
    };
    auto const truth = [known](bool holds) {
        return outcome{boolean_value(holds, known)};
    };
    auto const answer = [&store](foundation::result<bignum> const &n) {
        return to_outcome(foundation::and_then(
            n, [&store](bignum const &k) { return integer_value(k, store); }));
    };
    if (auto const how = rounding_of(op)) {
        bignum const divisor = numbers.size() > 1 ? numbers[1] : bignum{1};
        auto const divided =
            divide_rounding_integer(*how, numbers.front(), divisor);
        if (!divided.has_value()) {
            return outcome{divided.error()};
        }
        auto const &[quotient, remainder] = divided.value();
        auto const kept = integer_value(remainder, store);
        if (op == builtin_op::mod || op == builtin_op::rem ||
            !kept.has_value()) {
            return to_outcome(kept);
        }
        auto const rounded = integer_value(quotient, store);
        if (!rounded.has_value()) {
            return outcome{rounded.error()};
        }
        std::array const both{rounded.value(), kept.value()};
        multiple_values::list all;
        all.append_range(both);
        return outcome{multiple_values{all, nil_value(known)}};
    }
    // Only + and * take no arguments; every other operation has a first.
    if (op == builtin_op::add) {
        return answer(std::ranges::fold_left(numbers, bignum{}, std::plus<>{}));
    }
    if (op == builtin_op::multiply) {
        return answer(
            std::ranges::fold_left(numbers, bignum{1}, std::multiplies<>{}));
    }
    auto const &first = numbers.front();
    switch (op) {
    case builtin_op::subtract:
        if (numbers.size() == 1) {
            return answer(-first);
        }
        return answer(std::ranges::fold_left(numbers | std::views::drop(1),
                                             first, std::minus<>{}));
    case builtin_op::divide:
        // A quotient of integers is a rational, so `/` is computed with
        // rationals, and its answer is an integer when the division is
        // exact.
        return apply_rational(op, args, store, known);
    case builtin_op::one_plus:
        return answer(first + bignum{1});
    case builtin_op::one_minus:
        return answer(first - bignum{1});
    case builtin_op::abs:
        return answer(first.negative() ? -first : first);
    case builtin_op::min:
        return answer(std::ranges::min(numbers));
    case builtin_op::max:
        return answer(std::ranges::max(numbers));
    case builtin_op::zerop:
        return truth(first.is_zero());
    case builtin_op::plusp:
        return truth(!first.is_zero() && !first.negative());
    case builtin_op::minusp:
        return truth(first.negative());
    case builtin_op::evenp:
        return truth(!first.is_odd());
    case builtin_op::oddp:
        return truth(first.is_odd());
    case builtin_op::numeric_equal:
        return truth(ordered(std::ranges::not_equal_to{}));
    case builtin_op::less:
        return truth(ordered(std::ranges::greater_equal{}));
    case builtin_op::greater:
        return truth(ordered(std::ranges::less_equal{}));
    case builtin_op::less_equal:
        return truth(ordered(std::ranges::greater{}));
    case builtin_op::greater_equal:
        return truth(ordered(std::ranges::less{}));
    case builtin_op::not_equal:
        return truth(std::ranges::none_of(
            std::views::enumerate(numbers), [&numbers](auto const &indexed) {
                auto const &[position, n] = indexed;
                return std::ranges::contains(
                    numbers | std::views::drop(position + 1), n);
            }));
    default:
        break;
    }
    return foundation::parse_error{{}, "not a numeric operation"};
}

/// Returns true if @p v is an integer that is not negative.
[[nodiscard]] constexpr auto is_natural(value const &v) -> bool {
    if (auto const *small = std::get_if<value_fixnum>(&v)) {
        return small->value >= 0;
    }
    auto const *big = std::get_if<value_bignum>(&v);
    return big != nullptr && !big->ref.negative();
}

/// Returns the test argument @p position of @p op must pass.
///
/// EVENP, ODDP and the integer functions take integers, and ISQRT and the
/// index of LOGBITP integers that are not negative. NUMERATOR and
/// DENOMINATOR take rationals, and FLOAT's prototype is a float, as are the
/// arguments of DECODE-FLOAT and its relatives. Every other
/// argument of a numeric function must be a real: every number `cl` has is
/// one, so a real is also what a function that takes a number needs.
[[nodiscard]] constexpr auto numeric_argument_test(builtin_op op,
                                                   std::size_t position)
    -> bool (*)(value const &) {
    switch (op) {
    case builtin_op::isqrt:
        return is_natural;
    case builtin_op::logbitp:
        return position == 0 ? is_natural : is_integer;
    case builtin_op::expt:
    case builtin_op::signum:
        return is_real;
    case builtin_op::numerator:
    case builtin_op::denominator:
        return is_rational;
    case builtin_op::float_:
        return position == 0 ? is_real : is_float;
    case builtin_op::evenp:
    case builtin_op::oddp:
        return is_integer;
    case builtin_op::scale_float:
        return position == 0 ? is_float : is_integer;
    case builtin_op::decode_float:
    case builtin_op::integer_decode_float:
    case builtin_op::float_sign:
    case builtin_op::float_digits:
    case builtin_op::float_precision:
    case builtin_op::float_radix:
        return is_float;
    default:
        return is_integer_function(op) ? is_integer : is_real;
    }
}

/// Returns the position of the first of @p args that @p op cannot take, if
/// one is.
template <class Args>
[[nodiscard]] constexpr auto unfit_numeric_argument(builtin_op op,
                                                    Args const &args)
    -> std::optional<std::size_t> {
    auto const indexed = std::views::enumerate(args);
    auto const unfit = std::ranges::find_if(indexed, [op](auto const &each) {
        auto const &[position, v] = each;
        return !numeric_argument_test(op,
                                      static_cast<std::size_t>(position))(v);
    });
    if (unfit == std::ranges::end(indexed)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(std::get<0>(*unfit));
}

/// Returns the size of @p n as a `long long`, if it has one.
[[nodiscard]] constexpr auto small_size(bignum const &n)
    -> std::optional<long long> {
    auto const size = small_magnitude(n);
    if (!size || *size > static_cast<std::uint64_t>(
                             std::numeric_limits<long long>::max())) {
        return std::nullopt;
    }
    return static_cast<long long>(*size);
}

/// The diagnosis of an integer too large for the digit pool, made before
/// the integer is computed.
[[nodiscard]] constexpr auto too_large_integer() -> outcome {
    return foundation::parse_error{{}, "bignum storage is full"};
}

/// Applies EXPT to @p args, a rational base and an integer power.
///
/// Zero, one and minus one to any power are answered without computing it.
/// Any other base has at least two bits in its numerator or denominator, so
/// its power has at least the power's size in bits, and a power too large
/// for @p store's digit pool is refused before repeated squaring starts.
template <class Args, class Heap>
[[nodiscard]] constexpr auto apply_expt(Args const &args, Heap &store)
    -> outcome {
    auto const base = rational_of(args[0], store);
    auto const exponent = integer_of(args[1], store);
    auto const answer = [&store](rational const &r) {
        return to_outcome(rational_value(r, store));
    };
    if (exponent.is_zero()) {
        return outcome{value{value_fixnum{1}}};
    }
    if (base.is_zero()) {
        if (exponent.negative()) {
            return foundation::parse_error{{}, "division by zero"};
        }
        return outcome{args[0]};
    }
    auto const size_of = [](bignum const &n) { return n.negative() ? -n : n; };
    auto const bits = std::max(integer_length(size_of(base.numerator())),
                               integer_length(base.denominator()));
    if (bits == 1) {
        // One or minus one, whose powers are one, except an odd power of
        // minus one.
        return answer(base.negative() && !exponent.is_odd() ? -base : base);
    }
    long long const capacity_bits =
        static_cast<long long>(Heap::digit_capacity()) * bignum_digit_bits;
    auto const size = small_size(size_of(exponent));
    if (!size || *size > capacity_bits / (bits - 1)) {
        return too_large_integer();
    }
    return answer(power(base, exponent.negative() ? -*size : *size));
}

/// Applies one of the integer functions, GCD through LOGBITP, to @p args.
///
/// Each computes with bignums. A result whose size can be known first, a
/// shift up or a power, is refused before it is computed if @p store's
/// digit pool could not hold it.
template <class Args, class Heap>
[[nodiscard]] constexpr auto
apply_integer_function(builtin_op op, Args const &args, Heap &store,
                       standard_symbols known) -> outcome {
    auto const answer = [&store](bignum const &n) {
        return to_outcome(integer_value(n, store));
    };
    if (op == builtin_op::expt) {
        return apply_expt(args, store);
    }
    if (op == builtin_op::signum) {
        auto const r = rational_of(args[0], store);
        return answer(bignum{r.is_zero() ? 0 : r.negative() ? -1 : 1});
    }
    auto const numbers = args | std::views::transform([&store](value const &v) {
                             return integer_of(v, store);
                         }) |
                         std::ranges::to<std::vector>();
    auto const bitwise_fold = [&](bitwise how, long long identity) {
        return answer(std::ranges::fold_left(
            numbers, bignum{identity}, [how](bignum const &a, bignum const &b) {
                return logical(how, a, b);
            }));
    };
    switch (op) {
    case builtin_op::gcd:
        return answer(std::ranges::fold_left(
            numbers, bignum{},
            [](bignum const &a, bignum const &b) { return gcd(a, b); }));
    case builtin_op::lcm:
        return answer(std::ranges::fold_left(
            numbers, bignum{1}, [](bignum const &a, bignum const &b) {
                if (a.is_zero() || b.is_zero()) {
                    return bignum{};
                }
                auto const multiple = truncate_divide(a, gcd(a, b)).first * b;
                return multiple.negative() ? -multiple : multiple;
            }));
    case builtin_op::logand:
        return bitwise_fold(bitwise::and_, -1);
    case builtin_op::logior:
        return bitwise_fold(bitwise::ior, 0);
    case builtin_op::logxor:
        return bitwise_fold(bitwise::xor_, 0);
    case builtin_op::logeqv:
        return bitwise_fold(bitwise::eqv, -1);
    case builtin_op::lognot:
        return answer(lognot(numbers[0]));
    case builtin_op::integer_length:
        return answer(bignum{integer_length(numbers[0])});
    case builtin_op::logcount:
        return answer(bignum{logcount(numbers[0])});
    case builtin_op::isqrt:
        return answer(isqrt(numbers[0]));
    case builtin_op::logbitp: {
        // An index too large for a `long long` is above every digit.
        auto const index = small_size(numbers[0]);
        return outcome{boolean_value(index ? logbitp(*index, numbers[1])
                                           : numbers[1].negative(),
                                     known)};
    }
    case builtin_op::ash: {
        auto const &n = numbers[0];
        auto const &count = numbers[1];
        if (n.is_zero()) {
            return answer(n);
        }
        auto const size = small_size(count.negative() ? -count : count);
        if (!count.negative()) {
            long long const capacity_bits =
                static_cast<long long>(Heap::digit_capacity()) *
                bignum_digit_bits;
            if (!size || *size > capacity_bits - integer_length(n)) {
                return too_large_integer();
            }
            return answer(arithmetic_shift(n, *size));
        }
        // A shift down past every bit leaves the sign alone.
        if (!size || *size > integer_length(n)) {
            return answer(bignum{n.negative() ? -1 : 0});
        }
        return answer(arithmetic_shift(n, -*size));
    }
    default:
        break;
    }
    return foundation::parse_error{{}, "not an integer function"};
}

// c546888a-c171-4cfe-b05b-e66b32e60eec
/// A real while it is being computed: a rational or a float.
using real = std::variant<rational, floating>;

/// Returns the real @p v holds.
/// @pre @p v is a real.
template <class Heap>
[[nodiscard]] constexpr auto real_of(value const &v, Heap const &store)
    -> real {
    if (auto const x = float_of(v)) {
        return *x;
    }
    return rational_of(v, store);
}

/// Returns the format of @p r, if it is a float.
[[nodiscard]] constexpr auto format_of(real const &r)
    -> std::optional<float_format> {
    if (auto const *x = std::get_if<floating>(&r)) {
        return x->format();
    }
    return std::nullopt;
}

/// Returns the format a result of @p a and @p b takes: the wider of their
/// float formats (CLHS 12.1.4.4), or single-float if neither is a float.
[[nodiscard]] constexpr auto result_format(real const &a, real const &b)
    -> float_format {
    auto const fa = format_of(a);
    auto const fb = format_of(b);
    if (fa && fb) {
        return wider(*fa, *fb);
    }
    return fa ? *fa : fb.value_or(float_format::single);
}

/// Returns @p r as a float of @p format, rounding a rational once
/// (CLHS 12.1.4.1).
[[nodiscard]] constexpr auto to_float(real const &r, float_format format)
    -> float_outcome {
    if (auto const *x = std::get_if<floating>(&r)) {
        return convert(*x, format);
    }
    return round_to_float(std::get<rational>(r), format);
}

/// The exact value of @p r; a float's is the rational it denotes.
[[nodiscard]] constexpr auto exact_of(real const &r) -> rational {
    if (auto const *x = std::get_if<floating>(&r)) {
        return exact(*x);
    }
    return std::get<rational>(r);
}

/// Applies @p op to @p a and @p b with contagion: two rationals give a
/// rational, and a float makes the result a float of the wider format, the
/// rational first converted to it.
[[nodiscard]] constexpr auto combine_real(float_operation op, real const &a,
                                          real const &b)
    -> std::expected<real, float_trap> {
    if (!format_of(a) && !format_of(b)) {
        auto const &x = std::get<rational>(a);
        auto const &y = std::get<rational>(b);
        switch (op) {
        case float_operation::add:
            return real{x + y};
        case float_operation::subtract:
            return real{x - y};
        case float_operation::multiply:
            return real{x * y};
        case float_operation::divide:
            break;
        }
        if (y.is_zero()) {
            return std::unexpected{float_trap::division_by_zero};
        }
        return real{x / y};
    }
    auto const format = result_format(a, b);
    return to_float(a, format).and_then([&](floating const &x) {
        return to_float(b, format).and_then([&](floating const &y) {
            return combine(op, x, y).transform(
                [](floating const &z) { return real{z}; });
        });
    });
}

/// Compares two reals by their exact values (CLHS 12.1.4.1), so `=` and
/// the orderings are transitive; both zeros of a float are zero.
[[nodiscard]] constexpr auto compare_real(real const &a, real const &b)
    -> std::strong_ordering {
    auto const *x = std::get_if<floating>(&a);
    auto const *y = std::get_if<floating>(&b);
    if (x != nullptr && y != nullptr) {
        // A single-float's value is a double's, so comparing the doubles is
        // exact.
        double const u = x->as_double();
        double const v = y->as_double();
        return u < v   ? std::strong_ordering::less
               : u > v ? std::strong_ordering::greater
                       : std::strong_ordering::equal;
    }
    return exact_of(a) <=> exact_of(b);
}

/// The quotient and remainder FLOOR, CEILING, TRUNCATE and ROUND return
/// when a float is among their arguments.
struct float_division {
    bignum quotient{};    ///< An integer.
    floating remainder{}; ///< A float of the arguments' format.
};

/// Several reals, the values DECODE-FLOAT and FFLOOR return.
using real_values = std::vector<real>;

/// What a numeric function computes when a float is among its arguments:
/// a real, a truth value, a quotient and a remainder, one of the arguments
/// as it is, as MIN and MAX return one, or several reals.
using float_answer =
    std::variant<real, bool, float_division, value, real_values>;

/// Divides as FLOOR, CEILING, TRUNCATE and ROUND do when a float is among
/// @p number and @p divisor, as SBCL computes it: the quotient is the float
/// quotient rounded as @p how says, and the remainder is computed in the
/// float format, number less quotient times divisor.
[[nodiscard]] constexpr auto divide_float(rounding how, real const &number,
                                          real const &divisor)
    -> std::expected<float_division, float_trap> {
    auto const format = result_format(number, divisor);
    return to_float(number, format).and_then([&](floating const &x) {
        return to_float(divisor, format).and_then([&](floating const &y) {
            return combine(float_operation::divide, x, y)
                .and_then([&](floating const &q) {
                    auto quotient = divide_rounding_rational(
                                        how, exact(q), rational{bignum{1}})
                                        .first;
                    // The rounded quotient is an integer the format holds:
                    // a float at least two to the precision is one already.
                    auto const whole =
                        round_to_float(rational{quotient}, format).value();
                    return combine(float_operation::multiply, whole, y)
                        .and_then([&](floating const &product) {
                            return combine(float_operation::subtract, x,
                                           product);
                        })
                        .transform([&](floating const &remainder) {
                            return float_division{quotient, remainder};
                        });
                });
        });
    });
}

/// EXPT with a float among @p base and @p power, or a power that is a ratio,
/// as SBCL computes it.
///
/// An integer power of a float is in the base's format, and one or a zero
/// without computing it when the power or the base is zero. Any other power
/// is in the wider format of the two, or single-float if neither is a float:
/// a negative base has a real power only if the power is an integer, and a
/// complex one otherwise.
[[nodiscard]] constexpr auto float_expt(real const &base, real const &power)
    -> std::expected<real, float_trap> {
    auto const one = [](float_format format) {
        return real{round_to_float(rational{bignum{1}}, format).value()};
    };
    auto const answer =
        [](float_outcome const &r) -> std::expected<real, float_trap> {
        return r.transform([](floating const &x) { return real{x}; });
    };
    if (auto const *n = std::get_if<rational>(&power);
        n != nullptr && n->is_integer()) {
        auto const &x = std::get<floating>(base);
        auto const format = x.format();
        auto const &count = n->numerator();
        bool const negative = x.negative() && count.is_odd();
        if (count.is_zero()) {
            return one(format);
        }
        if (x.is_zero()) {
            if (count.negative()) {
                return std::unexpected{float_trap::division_by_zero};
            }
            return real{detail::signed_zero(format, negative)};
        }
        auto const size = small_magnitude(count);
        if (!size || *size > (std::uint64_t{1} << 53)) {
            // A power this large is one, a zero or too large.
            double const magnitude =
                x.as_double() < 0 ? -x.as_double() : x.as_double();
            if (magnitude == 1.0) {
                return negative ? real{-std::get<floating>(one(format))}
                                : one(format);
            }
            if ((magnitude > 1.0) != count.negative()) {
                return std::unexpected{float_trap::overflow};
            }
            return real{detail::signed_zero(format, negative)};
        }
        double const exponent = static_cast<double>(*size);
        return answer(float_power(x.as_double(),
                                  count.negative() ? -exponent : exponent,
                                  format, negative));
    }
    auto const format = result_format(base, power);
    return to_float(base, format).and_then([&](floating const &x) {
        return to_float(power, format)
            .and_then(
                [&](floating const &p) -> std::expected<real, float_trap> {
                    if (p.is_zero()) {
                        return one(format);
                    }
                    if (x.is_zero()) {
                        if (p.negative()) {
                            return std::unexpected{
                                float_trap::division_by_zero};
                        }
                        return real{detail::signed_zero(format, false)};
                    }
                    auto const exact_power = exact(p);
                    if (x.negative() && !exact_power.is_integer()) {
                        return std::unexpected{float_trap::complex_result};
                    }
                    bool const negative =
                        x.negative() && exact_power.numerator().is_odd();
                    return answer(float_power(x.as_double(), p.as_double(),
                                              format, negative));
                });
    });
}

// 55273e50-04d9-4e6e-ad25-0c5e163ffb84
/// Returns true if @p r is negative, or a float whose sign bit is set.
[[nodiscard]] constexpr auto sign_bit(real const &r) -> bool {
    if (auto const *x = std::get_if<floating>(&r)) {
        return x->negative();
    }
    return std::get<rational>(r).negative();
}

/// Returns @p r as a double-float, as SBCL coerces an argument to a
/// function it computes in double.
[[nodiscard]] constexpr auto as_double(real const &r)
    -> std::expected<double, float_trap> {
    return to_float(r, float_format::double_).transform([](floating const &x) {
        return x.as_double();
    });
}

/// Returns @p d rounded to @p format, as a real.
[[nodiscard]] constexpr auto in_format(double d, float_format format)
    -> std::expected<real, float_trap> {
    return convert(floating::of_double(d), format)
        .transform([](floating const &x) { return real{x}; });
}

/// Returns @p a over @p b in double, `division_by_zero` if @p b is zero.
[[nodiscard]] constexpr auto double_quotient(double a, double b)
    -> std::expected<double, float_trap> {
    return combine(float_operation::divide, floating::of_double(a),
                   floating::of_double(b))
        .transform([](floating const &x) { return x.as_double(); });
}

/// Applies @p f to @p x as SBCL does: in double, the result rounded to the
/// format of @p x, or to single-float if @p x is rational.
[[nodiscard]] constexpr auto apply_elementary(float_function f, real const &x)
    -> std::expected<real, float_trap> {
    auto const format = format_of(x).value_or(float_format::single);
    return as_double(x)
        .and_then([f](double d) { return elementary(f, d); })
        .and_then([format](floating const &r) {
            return in_format(r.as_double(), format);
        });
}

/// The binary logarithm of e as SBCL computes it, the natural logarithm of
/// the double nearest e over that of two, by which it divides a binary
/// logarithm to make a natural one.
inline constexpr double log2_of_e = std::log(std::exp(1.0)) / std::log(2.0);

/// Returns the binary logarithm of @p x, a double-float, as SBCL's LOG2
/// computes it, with the C library's `log2`.
[[nodiscard]] constexpr auto binary_log(double x)
    -> std::expected<double, float_trap> {
    return elementary(float_function::log2, x).transform([](floating const &l) {
        return l.as_double();
    });
}

/// Returns the binary logarithm of @p n as SBCL's LOG2 computes it: in double
/// if @p n has fewer bits than a double's significand, and otherwise as its
/// length plus the binary logarithm of its top 53 bits scaled below one, so an
/// integer too large for a double still has one.
[[nodiscard]] constexpr auto integer_binary_log(bignum const &n)
    -> std::expected<double, float_trap> {
    if (n.negative()) {
        return std::unexpected{float_trap::complex_result};
    }
    long long const length = integer_length(n);
    int const digits = traits_of(float_format::double_).precision;
    if (length < digits) {
        return as_double(real{rational{n}}).and_then(binary_log);
    }
    auto const top =
        as_double(real{rational{arithmetic_shift(n, digits - length)}});
    return top
        .and_then(
            [digits](double t) { return binary_log(std::ldexp(t, -digits)); })
        .transform([length](double fraction) {
            return static_cast<double>(length) + fraction;
        });
}

/// Returns LOG of @p x, one argument, as SBCL computes it.
///
/// A float's logarithm is computed in double and rounded to its format. A
/// rational's is a single-float: an integer's is its binary logarithm over
/// that of e, and a ratio's is the logarithm of one plus a double if its
/// numerator and denominator have the same length, and otherwise the
/// difference of their binary logarithms over that of e.
[[nodiscard]] constexpr auto natural_log(real const &x)
    -> std::expected<real, float_trap> {
    if (format_of(x)) {
        return apply_elementary(float_function::log, x);
    }
    auto const &r = std::get<rational>(x);
    if (r.negative()) {
        return std::unexpected{float_trap::complex_result};
    }
    auto const single = [](double d) {
        return in_format(d, float_format::single);
    };
    auto const over_log2_of_e = [](double d) { return d / log2_of_e; };
    if (r.is_integer()) {
        return integer_binary_log(r.numerator())
            .transform(over_log2_of_e)
            .and_then(single);
    }
    if (integer_length(r.numerator()) == integer_length(r.denominator())) {
        return as_double(real{r - rational{bignum{1}}})
            .and_then(
                [](double d) { return elementary(float_function::log1p, d); })
            .and_then(
                [&single](floating const &l) { return single(l.as_double()); });
    }
    return integer_binary_log(r.numerator())
        .and_then([&r](double top) {
            return integer_binary_log(r.denominator())
                .transform([top](double bottom) { return top - bottom; });
        })
        .transform(over_log2_of_e)
        .and_then(single);
}

/// Returns LOG of @p number to @p base as SBCL computes it.
///
/// A zero base gives a zero, a double-float if either argument is one. Two
/// positive integers give the quotient of their binary logarithms as a
/// single-float, an integer and a double-float the quotient of their binary
/// logarithms in double, and anything else the quotient of the two natural
/// logarithms, with contagion. So (log 100 10d0) is exactly 2.0d0, and
/// (log 100d0 10d0) need not be.
[[nodiscard]] constexpr auto log_to_base(real const &number, real const &base)
    -> std::expected<real, float_trap> {
    auto const is_double = [](real const &r) {
        return format_of(r) == float_format::double_;
    };
    auto const is_integer = [](real const &r) {
        auto const *q = std::get_if<rational>(&r);
        return q != nullptr && q->is_integer();
    };
    auto const quotient_in = [](float_format format) {
        return [format](double top, double bottom) {
            return double_quotient(top, bottom).and_then([format](double q) {
                return in_format(q, format);
            });
        };
    };
    auto const binary_log_of = [&is_integer](real const &r) {
        return is_integer(r)
                   ? integer_binary_log(std::get<rational>(r).numerator())
                   : as_double(r).and_then(binary_log);
    };
    if (compare_real(base, real{rational{}}) == std::strong_ordering::equal) {
        return real{detail::signed_zero(is_double(number) || is_double(base)
                                            ? float_format::double_
                                            : float_format::single,
                                        false)};
    }
    bool const integers =
        is_integer(number) && is_integer(base) && !sign_bit(number) &&
        !sign_bit(base) &&
        compare_real(number, real{rational{}}) != std::strong_ordering::equal;
    bool const mixed = (is_integer(number) && is_double(base)) ||
                       (is_double(number) && is_integer(base));
    if (integers || mixed) {
        auto const format =
            integers ? float_format::single : float_format::double_;
        return binary_log_of(number).and_then([&](double top) {
            return binary_log_of(base).and_then([&](double bottom) {
                return quotient_in(format)(top, bottom);
            });
        });
    }
    return natural_log(number).and_then([&base](real const &top) {
        return natural_log(base).and_then([&top](real const &bottom) {
            return combine_real(float_operation::divide, top, bottom);
        });
    });
}

/// Returns ATAN of @p y and @p x as SBCL computes it: in double, a
/// double-float if either argument is one and a single-float otherwise.
[[nodiscard]] constexpr auto arc_tangent_of(real const &y, real const &x)
    -> std::expected<real, float_trap> {
    auto const format = format_of(y) == float_format::double_ ||
                                format_of(x) == float_format::double_
                            ? float_format::double_
                            : float_format::single;
    return as_double(y).and_then([&](double a) {
        return as_double(x)
            .and_then([a](double b) { return arc_tangent(a, b); })
            .and_then([format](floating const &r) {
                return in_format(r.as_double(), format);
            });
    });
}

/// Divides as FFLOOR, FCEILING, FTRUNCATE and FROUND do, as SBCL computes
/// it: the quotient is the one FLOOR and its relatives give, as a float of
/// the arguments' format, or a single-float for two rationals, and the
/// remainder is theirs too. A zero quotient has the sign of the exact
/// quotient, so (fceiling -1/2) is -0.0.
[[nodiscard]] constexpr auto divide_to_float(rounding how, real const &number,
                                             real const &divisor)
    -> std::expected<real_values, float_trap> {
    bool const negative =
        sign_bit(number) != sign_bit(divisor) &&
        (format_of(number) ||
         compare_real(number, real{rational{}}) != std::strong_ordering::equal);
    auto const pair = [](floating const &quotient, real const &remainder) {
        return real_values{real{quotient}, remainder};
    };
    if (!format_of(number) && !format_of(divisor)) {
        auto const &y = std::get<rational>(divisor);
        if (y.is_zero()) {
            return std::unexpected{float_trap::division_by_zero};
        }
        auto [quotient, remainder] =
            divide_rounding_rational(how, std::get<rational>(number), y);
        return round_to_float(rational{quotient}, float_format::single,
                              negative)
            .transform(
                [&](floating const &q) { return pair(q, real{remainder}); });
    }
    // The remainder is the number less the float quotient times the
    // divisor, so a zero quotient's sign reaches it: (ffloor -0.0) has the
    // remainder 0.0.
    auto const format = result_format(number, divisor);
    return divide_float(how, number, divisor)
        .and_then([&](float_division const &d) {
            return round_to_float(rational{d.quotient}, format, negative);
        })
        .and_then([&](floating const &q) {
            return to_float(number, format).and_then([&](floating const &x) {
                return to_float(divisor, format)
                    .and_then([&](floating const &y) {
                        return combine(float_operation::multiply, q, y);
                    })
                    .and_then([&](floating const &product) {
                        return combine(float_operation::subtract, x, product);
                    })
                    .transform([&](floating const &remainder) {
                        return pair(q, real{remainder});
                    });
            });
        });
}

/// Returns DECODE-FLOAT of @p x: its significand as a float of its format
/// at least a half and below one, its exponent, and its sign as a float.
/// A zero's significand is a positive zero and its exponent zero, and a
/// subnormal's significand is normalized, as SBCL decodes them.
[[nodiscard]] constexpr auto decode(floating const &x) -> real_values {
    auto const parts = decompose(x);
    auto const one = round_to_float(rational{bignum{1}}, x.format()).value();
    real const sign{parts.negative ? -one : one};
    if (parts.significand == 0) {
        return real_values{real{detail::signed_zero(x.format(), false)},
                           real{rational{}}, sign};
    }
    auto const width =
        static_cast<long long>(std::bit_width(parts.significand));
    auto const significand =
        round_to_float(rational::in_lowest_terms(
                           bignum{static_cast<long long>(parts.significand)},
                           arithmetic_shift(bignum{1}, width)),
                       x.format())
            .value();
    return real_values{real{significand},
                       real{rational{bignum{parts.exponent + width}}}, sign};
}

/// Returns INTEGER-DECODE-FLOAT of @p x: its significand and exponent as
/// integers, and its sign as one or minus one. A zero's exponent is zero.
[[nodiscard]] constexpr auto integer_decode(floating const &x) -> real_values {
    auto const parts = decompose(x);
    long long const exponent = parts.significand == 0 ? 0 : parts.exponent;
    return real_values{
        real{rational{bignum{static_cast<long long>(parts.significand)}}},
        real{rational{bignum{exponent}}},
        real{rational{bignum{parts.negative ? -1 : 1}}}};
}

/// Returns FLOAT-SIGN of @p x and @p magnitude: the magnitude of
/// @p magnitude with the sign of @p x, in the wider of their formats.
[[nodiscard]] constexpr auto float_sign_of(floating const &x,
                                           floating const &magnitude)
    -> floating {
    auto const wide =
        convert(magnitude, wider(x.format(), magnitude.format())).value();
    auto const positive = wide.negative() ? -wide : wide;
    return x.negative() ? -positive : positive;
}

/// Returns the count SCALE-FLOAT scales by, clamped to a size past which
/// every float overflows or vanishes.
[[nodiscard]] constexpr auto scale_count(bignum const &n) -> long long {
    constexpr long long beyond = 1 << 20;
    auto const size = small_magnitude(n);
    long long const magnitude =
        !size || *size > static_cast<std::uint64_t>(beyond)
            ? beyond
            : static_cast<long long>(*size);
    return n.negative() ? -magnitude : magnitude;
}
/// Computes the float function @p op, FFLOOR through FLOAT-RADIX, on
/// @p numbers, reals of the types its arguments must have.
[[nodiscard]] constexpr auto
compute_float_function(builtin_op op, std::span<real const> numbers)
    -> std::expected<float_answer, float_trap> {
    using computed = std::expected<float_answer, float_trap>;
    auto const as_answer =
        [](std::expected<real, float_trap> const &r) -> computed {
        return r.transform([](real const &x) { return float_answer{x}; });
    };
    auto const integer = [](long long n) {
        return computed{real{rational{bignum{n}}}};
    };
    auto const &first = numbers.front();
    if (auto const how = float_rounding_of(op)) {
        real const one{rational{bignum{1}}};
        return divide_to_float(*how, first,
                               numbers.size() > 1 ? numbers[1] : one)
            .transform([](real_values const &v) { return float_answer{v}; });
    }
    switch (op) {
    case builtin_op::sqrt:
        return as_answer(apply_elementary(float_function::sqrt, first));
    case builtin_op::exp:
        return as_answer(apply_elementary(float_function::exp, first));
    case builtin_op::log:
        return as_answer(numbers.size() > 1 ? log_to_base(first, numbers[1])
                                            : natural_log(first));
    case builtin_op::sin:
        return as_answer(apply_elementary(float_function::sin, first));
    case builtin_op::cos:
        return as_answer(apply_elementary(float_function::cos, first));
    case builtin_op::tan:
        return as_answer(apply_elementary(float_function::tan, first));
    case builtin_op::asin:
        return as_answer(apply_elementary(float_function::asin, first));
    case builtin_op::acos:
        return as_answer(apply_elementary(float_function::acos, first));
    case builtin_op::atan:
        return as_answer(numbers.size() > 1
                             ? arc_tangent_of(first, numbers[1])
                             : apply_elementary(float_function::atan, first));
    case builtin_op::sinh:
        return as_answer(apply_elementary(float_function::sinh, first));
    case builtin_op::cosh:
        return as_answer(apply_elementary(float_function::cosh, first));
    case builtin_op::tanh:
        return as_answer(apply_elementary(float_function::tanh, first));
    default:
        break;
    }
    auto const &x = std::get<floating>(first);
    auto const parts = decompose(x);
    switch (op) {
    case builtin_op::decode_float:
        return computed{decode(x)};
    case builtin_op::integer_decode_float:
        return computed{integer_decode(x)};
    case builtin_op::scale_float:
        return as_answer(
            scale(x, scale_count(std::get<rational>(numbers[1]).numerator()))
                .transform([](floating const &r) { return real{r}; }));
    case builtin_op::float_sign: {
        auto const magnitude =
            numbers.size() > 1
                ? std::get<floating>(numbers[1])
                : round_to_float(rational{bignum{1}}, x.format()).value();
        return computed{real{float_sign_of(x, magnitude)}};
    }
    case builtin_op::float_digits:
        return integer(traits_of(x.format()).precision);
    case builtin_op::float_precision:
        return integer(std::bit_width(parts.significand));
    default:
        break;
    }
    // FLOAT-RADIX: every float `cl` has is binary.
    return integer(2);
}
// 55273e50-04d9-4e6e-ad25-0c5e163ffb84 end

/// Computes @p op on @p args, all reals with a float among them, or the
/// arguments of EXPT with a power that is a ratio, or of FLOAT.
///
/// The computation reads @p store and never writes it, so the machine can
/// ask it again for the condition a failure signals.
template <class Args, class Heap>
[[nodiscard]] constexpr auto compute_float(builtin_op op, Args const &args,
                                           Heap const &store)
    -> std::expected<float_answer, float_trap> {
    using computed = std::expected<float_answer, float_trap>;
    auto const numbers = args | std::views::transform([&store](value const &v) {
                             return real_of(v, store);
                         }) |
                         std::ranges::to<std::vector>();
    auto const as_answer =
        [](std::expected<real, float_trap> const &r) -> computed {
        return r.transform([](real const &x) { return float_answer{x}; });
    };
    auto const fold = [&numbers, &as_answer](float_operation how) {
        return as_answer(std::ranges::fold_left(
            numbers | std::views::drop(1),
            std::expected<real, float_trap>{numbers.front()},
            [how](std::expected<real, float_trap> const &so_far,
                  real const &next) {
                return so_far.and_then(
                    [&](real const &x) { return combine_real(how, x, next); });
            }));
    };
    auto const ordered = [&numbers](auto violates) {
        return computed{std::ranges::adjacent_find(
                            numbers, [&violates](real const &a, real const &b) {
                                return violates(compare_real(a, b));
                            }) == std::ranges::end(numbers)};
    };
    real const one{rational{bignum{1}}};
    auto const &first = numbers.front();
    if (auto const how = rounding_of(op)) {
        auto const divided =
            divide_float(*how, first, numbers.size() > 1 ? numbers[1] : one);
        if (op == builtin_op::mod || op == builtin_op::rem) {
            return divided.transform([](float_division const &d) {
                return float_answer{real{d.remainder}};
            });
        }
        return divided.transform(
            [](float_division const &d) { return float_answer{d}; });
    }
    auto const sign = [&first] {
        return compare_real(first, real{rational{}});
    };
    switch (op) {
    case builtin_op::add:
        return fold(float_operation::add);
    case builtin_op::multiply:
        return fold(float_operation::multiply);
    case builtin_op::subtract:
        if (numbers.size() == 1) {
            return computed{real{-std::get<floating>(first)}};
        }
        return fold(float_operation::subtract);
    case builtin_op::divide:
        if (numbers.size() == 1) {
            return as_answer(combine_real(float_operation::divide, one, first));
        }
        return fold(float_operation::divide);
    case builtin_op::one_plus:
        return as_answer(combine_real(float_operation::add, first, one));
    case builtin_op::one_minus:
        return as_answer(combine_real(float_operation::subtract, first, one));
    case builtin_op::abs: {
        auto const &x = std::get<floating>(first);
        return computed{real{x.negative() ? -x : x}};
    }
    case builtin_op::min:
    case builtin_op::max: {
        // The leftmost of the least or the greatest, returned as it is.
        auto const less = [](real const &a, real const &b) {
            return compare_real(a, b) == std::strong_ordering::less;
        };
        auto const chosen = op == builtin_op::min
                                ? std::ranges::min_element(numbers, less)
                                : std::ranges::max_element(numbers, less);
        return computed{args[static_cast<std::size_t>(
            std::ranges::distance(numbers.begin(), chosen))]};
    }
    case builtin_op::zerop:
        return computed{sign() == std::strong_ordering::equal};
    case builtin_op::plusp:
        return computed{sign() == std::strong_ordering::greater};
    case builtin_op::minusp:
        return computed{sign() == std::strong_ordering::less};
    case builtin_op::numeric_equal:
        return ordered([](auto o) { return o != std::strong_ordering::equal; });
    case builtin_op::less:
        return ordered([](auto o) { return o != std::strong_ordering::less; });
    case builtin_op::greater:
        return ordered(
            [](auto o) { return o != std::strong_ordering::greater; });
    case builtin_op::less_equal:
        return ordered(
            [](auto o) { return o == std::strong_ordering::greater; });
    case builtin_op::greater_equal:
        return ordered([](auto o) { return o == std::strong_ordering::less; });
    case builtin_op::not_equal:
        return computed{std::ranges::none_of(
            std::views::enumerate(numbers), [&numbers](auto const &indexed) {
                auto const &[position, n] = indexed;
                return std::ranges::any_of(
                    numbers | std::views::drop(position + 1),
                    [&n](real const &m) {
                        return compare_real(n, m) ==
                               std::strong_ordering::equal;
                    });
            })};
    case builtin_op::signum: {
        auto const &x = std::get<floating>(first);
        if (x.is_zero()) {
            return computed{real{x}};
        }
        auto const unit = round_to_float(rational{bignum{1}}, x.format());
        return computed{real{x.negative() ? -*unit : *unit}};
    }
    case builtin_op::rational:
        return computed{real{exact(std::get<floating>(first))}};
    case builtin_op::rationalize:
        return computed{real{rationalize(std::get<floating>(first))}};
    case builtin_op::float_: {
        auto const format =
            numbers.size() > 1
                ? *format_of(numbers[1])
                : format_of(first).value_or(float_format::single);
        return to_float(first, format).transform([](floating const &x) {
            return float_answer{real{x}};
        });
    }
    case builtin_op::expt:
        return as_answer(float_expt(first, numbers[1]));
    default:
        break;
    }
    return compute_float_function(op, numbers);
}

/// Returns true if @p op on @p args computes with floats: a float is among
/// them, or the operation is FLOAT or a float function, or EXPT's power is
/// a ratio.
template <class Args>
[[nodiscard]] constexpr auto computes_with_floats(builtin_op op,
                                                  Args const &args) -> bool {
    return op == builtin_op::float_ || is_float_function(op) ||
           std::ranges::any_of(args, is_float) ||
           (op == builtin_op::expt && is_ratio(args[1]));
}

/// The diagnostic of a float operation's failure.
[[nodiscard]] constexpr auto float_failure(float_trap trap) -> outcome {
    switch (trap) {
    case float_trap::overflow:
        return foundation::parse_error{{}, "floating-point overflow"};
    case float_trap::invalid_operation:
        return foundation::parse_error{{}, "floating-point invalid operation"};
    case float_trap::division_by_zero:
        return foundation::parse_error{{}, "division by zero"};
    case float_trap::complex_result:
        break;
    }
    return foundation::parse_error{{}, "complex numbers are not implemented"};
}

/// Applies @p op to @p args with a float among them, or FLOAT, or EXPT of a
/// ratio power, by @ref compute_float, and makes its answer a value.
template <class Args, class Heap>
[[nodiscard]] constexpr auto apply_float(builtin_op op, Args const &args,
                                         Heap &store, standard_symbols known)
    -> outcome {
    auto const computed = compute_float(op, args, store);
    if (!computed) {
        return float_failure(computed.error());
    }
    auto const real_answer = [&store](real const &r) -> outcome {
        if (auto const *x = std::get_if<floating>(&r)) {
            return outcome{float_value(*x)};
        }
        return to_outcome(rational_value(std::get<rational>(r), store));
    };
    auto const &answer = *computed;
    if (auto const *r = std::get_if<real>(&answer)) {
        return real_answer(*r);
    }
    if (auto const *holds = std::get_if<bool>(&answer)) {
        return outcome{boolean_value(*holds, known)};
    }
    if (auto const *v = std::get_if<value>(&answer)) {
        return outcome{*v};
    }
    if (auto const *several = std::get_if<real_values>(&answer)) {
        // The values are made left to right, and the first that does not
        // fit in the heap is the failure.
        using made = std::expected<multiple_values::list, outcome>;
        auto const all = std::ranges::fold_left(
            *several, made{}, [&real_answer](made so_far, real const &r) {
                return std::move(so_far).and_then(
                    [&](multiple_values::list values) -> made {
                        auto const v = real_answer(r);
                        if (v.is_error()) {
                            return std::unexpected{v};
                        }
                        values.push_back(v.as_value());
                        return values;
                    });
            });
        if (!all) {
            return all.error();
        }
        return outcome{multiple_values{*all, nil_value(known)}};
    }
    auto const &divided = std::get<float_division>(answer);
    auto const quotient = integer_value(divided.quotient, store);
    if (!quotient.has_value()) {
        return outcome{quotient.error()};
    }
    std::array const both{quotient.value(), float_value(divided.remainder)};
    multiple_values::list all;
    all.append_range(both);
    return outcome{multiple_values{all, nil_value(known)}};
}
// c546888a-c171-4cfe-b05b-e66b32e60eec end

/// Applies an arithmetic, comparison or predicate operation on numbers to
/// @p args.
///
/// NUMBERP, INTEGERP, RATIONALP and FLOATP take any object. Every other one
/// needs its arguments to be numbers of a kind, so the check is made once here.
/// Fixnum arguments take the fast path, @ref apply_fixnum, and whatever it
/// cannot answer, such as a result outside the fixnum range, is answered by
/// @ref apply_integer. Arguments with a ratio among them are answered by
/// @ref apply_rational, and those with a float among them by
/// @ref apply_float, so floats add one test to the fixnum path.
template <class Args, class Heap>
[[nodiscard]] constexpr auto apply_numeric(builtin_op op, Args const &args,
                                           Heap &store, standard_symbols known)
    -> outcome {
    switch (op) {
    case builtin_op::numberp:
        return outcome{boolean_value(is_real(args[0]), known)};
    case builtin_op::rationalp:
        return outcome{boolean_value(is_rational(args[0]), known)};
    case builtin_op::integerp:
        return outcome{boolean_value(is_integer(args[0]), known)};
    case builtin_op::floatp:
        return outcome{boolean_value(is_float(args[0]), known)};
    default:
        break;
    }
    if (unfit_numeric_argument(op, args)) {
        return foundation::parse_error{{}, "argument must be a number"};
    }
    if (computes_with_floats(op, args)) {
        return apply_float(op, args, store, known);
    }
    if (is_integer_function(op)) {
        return apply_integer_function(op, args, store, known);
    }
    switch (op) {
    case builtin_op::numerator:
        if (auto const *ratio = std::get_if<value_ratio>(&args[0])) {
            return outcome{store.ratio_parts(*ratio).car};
        }
        return outcome{args[0]};
    case builtin_op::denominator:
        if (auto const *ratio = std::get_if<value_ratio>(&args[0])) {
            return outcome{store.ratio_parts(*ratio).cdr};
        }
        return outcome{value{value_fixnum{1}}};
    case builtin_op::rational:
    case builtin_op::rationalize:
        // Every real `cl` has is rational, so each is its own rational.
        return outcome{args[0]};
    default:
        break;
    }
    if (std::ranges::any_of(args, is_ratio)) {
        return apply_rational(op, args, store, known);
    }
    if (std::ranges::all_of(args, is_fixnum)) {
        auto fast = apply_fixnum(op, args, known);
        if (!fast.is_error()) {
            return fast;
        }
    }
    return apply_integer(op, args, store, known);
}
// d9f29b5e-fcb0-4f9a-8071-dee5f907d22f end

// b7287297-13b5-4a8b-890e-4662aed306aa
/// Returns the character @p v holds, if it holds one.
[[nodiscard]] constexpr auto as_character(value const &v)
    -> std::optional<char> {
    auto const *held = std::get_if<value_character>(&v);
    return held != nullptr ? std::optional<char>{held->value} : std::nullopt;
}

/// Returns true if @p v is a character.
[[nodiscard]] constexpr auto is_character(value const &v) -> bool {
    return std::holds_alternative<value_character>(v);
}

/// The operations on characters and strings that read no symbol's name:
/// the character predicates and conversions, CHAR= and its relatives, CHAR
/// and SCHAR, and COPY-SEQ.
template <class Heap, class Args>
[[nodiscard]] constexpr auto apply_text_operation(builtin_op op,
                                                  Args const &args, Heap &store,
                                                  standard_symbols known)
    -> outcome {
    switch (op) {
    case builtin_op::characterp:
        return outcome{boolean_value(is_character(args[0]), known)};
    case builtin_op::stringp:
        return outcome{boolean_value(
            std::holds_alternative<value_string>(args[0]), known)};
    case builtin_op::code_char: {
        auto const code = as_index(args[0]);
        if (!code) {
            return foundation::parse_error{
                {}, "code-char needs a nonnegative integer"};
        }
        if (*code >= char_code_limit) {
            return outcome{nil_value(known)};
        }
        return outcome{value{value_character{static_cast<char>(*code)}}};
    }
    case builtin_op::char_:
    case builtin_op::schar: {
        auto const *text = std::get_if<value_string>(&args[0]);
        if (text == nullptr) {
            return foundation::parse_error{{}, "argument must be a string"};
        }
        auto const index = as_index(args[1]);
        if (!index || *index >= text->ref.length) {
            return foundation::parse_error{{}, "string index out of range"};
        }
        return outcome{value{value_character{store.string(text->ref)[*index]}}};
    }
    case builtin_op::copy_seq:
        if (auto const *text = std::get_if<value_string>(&args[0])) {
            return to_outcome(store.make_string(store.string(text->ref)));
        }
        if (auto const *vector = std::get_if<value_vector>(&args[0])) {
            return make_vector_of(
                store, store.list(store.vector_contents(*vector)), known);
        }
        return apply_list_operation(builtin_op::copy_list, args, store, known);
    default:
        break;
    }
    auto const characters =
        args |
        std::views::take(op == builtin_op::digit_char_p ? 1 : args.size());
    if (!std::ranges::all_of(characters, is_character)) {
        return foundation::parse_error{{}, "argument must be a character"};
    }
    if (auto const order = char_order_of(op)) {
        auto const chars = args | std::views::transform([](value const &v) {
                               return std::get<value_character>(v).value;
                           });
        return outcome{boolean_value(
            chars_in_order(order->first, order->second, chars), known)};
    }
    char const c = std::get<value_character>(args[0]).value;
    auto const character = [](char made) {
        return outcome{value{value_character{made}}};
    };
    switch (op) {
    case builtin_op::char_code:
        return outcome{value{value_fixnum{eval::char_code(c)}}};
    case builtin_op::char_upcase:
        return character(upcase(c));
    case builtin_op::char_downcase:
        return character(downcase(c));
    case builtin_op::upper_case_p:
        return outcome{boolean_value(is_upper(c), known)};
    case builtin_op::lower_case_p:
        return outcome{boolean_value(is_lower(c), known)};
    case builtin_op::alpha_char_p:
        return outcome{boolean_value(is_alpha(c), known)};
    case builtin_op::alphanumericp:
        return outcome{boolean_value(is_alphanumeric(c), known)};
    case builtin_op::digit_char_p: {
        auto const radix =
            args.size() > 1 ? as_index(args[1]) : std::optional<int>{10};
        if (!radix || *radix < 2 || *radix > 36) {
            return foundation::parse_error{
                {}, "radix must be an integer from 2 to 36"};
        }
        auto const weight = digit_weight(c, *radix);
        return outcome{weight ? value{value_fixnum{*weight}}
                              : nil_value(known)};
    }
    default:
        break;
    }
    return foundation::parse_error{{}, "not a character operation"};
}

/// Returns true if @p op is one of the operations
/// @ref apply_text_operation runs.
[[nodiscard]] constexpr auto handles_text(builtin_op op) -> bool {
    return row_of(op).families.has(builtin_family::text_operation);
}
// b7287297-13b5-4a8b-890e-4662aed306aa end

// 3dd07104-488b-4cb6-ab1f-9819d0a081a7
/// Returns true if @p object is a sequence that the store @p op may change:
/// a string for %SET-CHAR, a simple vector for %SET-SVREF, a vector or a
/// string for %SET-AREF, and any sequence for %SET-ELT.
[[nodiscard]] constexpr auto stores_into(builtin_op op, value const &object,
                                         standard_symbols known) -> bool {
    switch (op) {
    case builtin_op::set_char:
        return std::holds_alternative<value_string>(object);
    case builtin_op::set_svref:
        return std::holds_alternative<value_vector>(object);
    case builtin_op::set_aref:
        return is_vector(object);
    default:
        return is_sequence(object, known);
    }
}

/// Stores the object @p args[2] at the index @p args[1] of the sequence
/// @p args[0], and returns the object, as SETF of ELT, SVREF, AREF and
/// CHAR does.
///
/// A list's element and a vector's element are the car of a cell, so a
/// store replaces that car; a vector's list belongs to the vector alone,
/// so no other object sees the change. A string's character is replaced
/// in its own run of the pool, and a string holds only characters.
template <class Heap, class Args>
[[nodiscard]] constexpr auto store_element(builtin_op op, Args const &args,
                                           Heap &store, standard_symbols known)
    -> outcome {
    if (!stores_into(op, args[0], known)) {
        return foundation::parse_error{{}, "argument cannot hold the object"};
    }
    auto const index = as_index(args[1]);
    if (!index || *index >= sequence_length(store, args[0])) {
        return foundation::parse_error{{}, "sequence index out of range"};
    }
    if (auto const *text = std::get_if<value_string>(&args[0])) {
        auto const c = as_character(args[2]);
        if (!c) {
            return foundation::parse_error{{},
                                           "a string holds only characters"};
        }
        store.set_char(text->ref, *index, *c);
        return outcome{args[2]};
    }
    store.set_car(
        as_cons(follow_cdrs(store, listed(store, args[0]), *index).tail),
        args[2]);
    return outcome{args[2]};
}

/// Stores each of @p objects in the car of a cell of a list, from the cell
/// @p tail on, in order, as FILL and REPLACE do to a list or a vector.
///
/// The cursor is the fold's state, as in @ref follow_cdrs. Each object is
/// read before it is stored and before the cursor moves on, so @p objects
/// may be a view of the same list starting at or after @p tail.
/// @pre the list has a cell from @p tail on for each of @p objects
template <class Heap, std::ranges::input_range Objects>
constexpr auto store_elements(Heap &store, value tail, Objects &&objects)
    -> void {
    std::ranges::fold_left(std::forward<Objects>(objects), std::move(tail),
                           [&store](value at, auto const &object) {
                               cons_ref const cell = as_cons(at);
                               store.set_car(cell, value{object});
                               return store.cell(cell).cdr;
                           });
}
// 3dd07104-488b-4cb6-ab1f-9819d0a081a7 end

} // namespace detail

} // namespace smd::cl::eval

// c70bfa18-d14e-44d8-bd95-a7e5bed07fa1
template <class Args, class Heap, class Symbols>
constexpr auto smd::cl::eval::make_gensym(Args const &args, Heap const &store,
                                          Symbols &symbols)
    -> foundation::result<value> {
    if (args.size() > 1)
        return foundation::parse_error{{},
                                       "wrong number of arguments to gensym"};
    std::string_view prefix = "G";
    bool implicit = true;
    int suffix = 0;
    if (!args.empty()) {
        if (auto const *number = std::get_if<value_fixnum>(&args[0])) {
            implicit = false;
            suffix = number->value;
        } else if (auto const *text = std::get_if<value_string>(&args[0])) {
            prefix = store.string(text->ref);
        } else
            return foundation::parse_error{
                {}, "gensym argument must be a string or nonnegative integer"};
    }
    auto const counter = symbols.find("*GENSYM-COUNTER*");
    if (implicit) {
        auto const bound = counter ? symbols.value(*counter) : std::nullopt;
        auto const *number =
            bound ? std::get_if<value_fixnum>(&*bound) : nullptr;
        if (!number || number->value < 0)
            return foundation::parse_error{
                {}, "gensym counter must be a nonnegative integer"};
        suffix = number->value;
        if (suffix == std::numeric_limits<int>::max())
            return foundation::parse_error{
                {}, "gensym counter exceeds fixnum storage"};
    }
    if (suffix < 0)
        return foundation::parse_error{
            {}, "gensym argument must be a string or nonnegative integer"};
    std::array<char, 16> digits{};
    auto const converted =
        std::to_chars(digits.data(), digits.data() + digits.size(), suffix);
    int const count = static_cast<int>(converted.ptr - digits.data());
    if (symbols.size() == symbols.capacity() ||
        prefix.size() + count >
            static_cast<std::size_t>(symbols.name_chars_capacity() -
                                     symbols.name_chars_used())) {
        return foundation::parse_error{{}, "gensym symbol storage full"};
    }
    // The heap limits a string prefix to its own storage; no extra name cap.
    // Reserve once, using the symbol table's checked pool capacity above.
    std::string name(prefix);
    name.append(digits.data(), static_cast<std::size_t>(count));
    auto const id = symbols.make_uninterned(name);
    if (implicit)
        symbols.set_value(*counter, value{value_fixnum{suffix + 1}});
    return symbol_value(id);
}

// c70bfa18-d14e-44d8-bd95-a7e5bed07fa1 end

namespace smd::cl::eval {

// 1f9a4b57-2c1d-4a75-9a17-6b8b4b0f2a63
/// Applies the builtin @p op to @p args.
///
/// Returns an @ref outcome rather than a value because a builtin can fail —
/// but never unwinds: nothing here is a control-transfer operator, so the
/// third channel stays empty. A channel with no producer is not a channel
/// this function has to think about.
///
/// @tparam Heap  The @ref heap instantiation the arguments live in.
/// @tparam Args  A random-access range of @ref value.
/// @param  op    Which builtin.
/// @param  args  Its arguments, left to right.
/// @param  store The heap, for the builtins that allocate.
/// @param  known `NIL` and `T`, resolved.

template <class Heap, class Args>
[[nodiscard]] constexpr auto apply_builtin(builtin_op op, Args const &args,
                                           Heap &store, standard_symbols known)
    -> outcome {
    if (auto const arity = arity_of(op);
        !detail::arity_ok(args, arity.least, arity.most)) {
        return foundation::parse_error{{}, arity_message(op)};
    }
    if (auto const slot = slot_read_by(op)) {
        auto const read = read_condition_slot(store, args[0], *slot);
        if (!read) {
            return foundation::parse_error{
                {}, "argument must be a condition with that slot"};
        }
        return outcome{*read};
    }
    if (is_numeric(op)) {
        return detail::apply_numeric(op, args, store, known);
    }
    switch (op) {
    case builtin_op::gensym:
    case builtin_op::funcall:
    case builtin_op::apply:
    case builtin_op::signal:
    case builtin_op::error:
    case builtin_op::warn:
    case builtin_op::handler_bind:
    case builtin_op::make_condition:
    case builtin_op::typep:
    case builtin_op::restart_bind:
    case builtin_op::compute_restarts:
    case builtin_op::find_restart:
    case builtin_op::invoke_restart:
    case builtin_op::abort:
    case builtin_op::continue_:
    case builtin_op::muffle_warning:
    case builtin_op::store_value:
    case builtin_op::use_value:
    case builtin_op::cerror:
    case builtin_op::equal:
    case builtin_op::equalp:
    case builtin_op::type_of:
    case builtin_op::map_:
    case builtin_op::map_into:
        // Each of these reads a type name, which needs the symbol table, or
        // the restarts established on the machine's control stack, or runs
        // as a sequence of machine states.
        return foundation::parse_error{{},
                                       "function requires machine invocation"};
    case builtin_op::restart_name: {
        auto const *restart = std::get_if<value_restart>(&args[0]);
        if (restart == nullptr) {
            return foundation::parse_error{{}, "argument must be a restart"};
        }
        return outcome{store.cell(restart->cell).car};
    }
    case builtin_op::format_control:
    case builtin_op::format_arguments:
    case builtin_op::datum:
    case builtin_op::expected_type:
    case builtin_op::name:
    case builtin_op::operation:
    case builtin_op::operands:
        break;
    case builtin_op::car:
        return detail::cons_half(store, args[0], known,
                                 [](cons_cell const &c) { return c.car; });
    case builtin_op::cdr:
        return detail::cons_half(store, args[0], known,
                                 [](cons_cell const &c) { return c.cdr; });
    case builtin_op::append: {
        if (args.empty())
            return outcome{symbol_value(known.nil)};
        // Copy each proper prefix right-to-left, retaining the final cdr.
        auto const final = args[args.size() - 1];
        return to_outcome(foundation::fold_left_short(
            args | std::views::take(args.size() - 1) | std::views::reverse,
            final,
            [&](value tail, value const &prefix) -> foundation::result<value> {
                auto rest = prefix;
                auto reversed = foundation::fold_left_short(
                    store.list(prefix), symbol_value(known.nil),
                    [&](value reversed, value const &element) {
                        rest = store.cell(as_cons(rest)).cdr;
                        return store.cons(element, reversed);
                    });
                if (!is_false(rest, known))
                    return foundation::parse_error{
                        {}, "append requires proper prefix lists"};
                return foundation::and_then(
                    reversed, [&](value const &backwards) {
                        return foundation::fold_left_short(
                            store.list(backwards), tail,
                            [&](value result, value const &element) {
                                return store.cons(element, result);
                            });
                    });
            }));
    }
    case builtin_op::cons:
        return to_outcome(store.cons(args[0], args[1]));
    case builtin_op::list:
        return detail::make_list(store, args, known);
    case builtin_op::null:
    case builtin_op::not_:
        return outcome{boolean_value(is_false(args[0], known), known)};
    case builtin_op::eq:
    case builtin_op::eql:
        // The two coincide today, and not for the pivot's reason. DIV-0002
        // had them coincide because both were string comparison on a symbol
        // name. Here identity is real — an id, a cell index, a pool offset —
        // and a fixnum is an immediate. A bignum is boxed, but the heap
        // interns it, so two bignums with one value have one handle, and EQ
        // of them is true, which ANSI allows. Ratios and floats are what will
        // separate the two.
        return outcome{boolean_value(args[0] == args[1], known)};
    case builtin_op::atom:
        return outcome{boolean_value(!detail::is_cons(args[0]), known)};
    case builtin_op::consp:
        return outcome{boolean_value(detail::is_cons(args[0]), known)};
    case builtin_op::symbolp:
        return outcome{boolean_value(
            std::holds_alternative<value_symbol>(args[0]), known)};
    case builtin_op::values: {
        if (args.size() > multiple_values_limit) {
            return foundation::parse_error{{}, "too many values"};
        }
        multiple_values::list all;
        all.append_range(args);
        return outcome{multiple_values{all, nil_value(known)}};
    }
    case builtin_op::values_list:
        return detail::spread_list(store, args[0], known);
    case builtin_op::length:
        if (detail::is_vector(args[0])) {
            return outcome{
                value{value_fixnum{detail::sequence_length(store, args[0])}}};
        }
        if (!is_false(args[0], known) && !detail::is_cons(args[0])) {
            return foundation::parse_error{{}, "argument must be a sequence"};
        }
        return outcome{value{value_fixnum{
            static_cast<int>(std::ranges::distance(store.list(args[0])))}}};
    case builtin_op::set_elt:
    case builtin_op::set_svref:
    case builtin_op::set_aref:
    case builtin_op::set_char:
        return detail::store_element(op, args, store, known);
    default:
        if (walks_list(op) || reads_names(op)) {
            return foundation::parse_error{
                {}, "function requires machine invocation"};
        }
        if (detail::handles_text(op)) {
            return detail::apply_text_operation(op, args, store, known);
        }
        return detail::apply_list_operation(op, args, store, known);
    }
    return foundation::parse_error{{}, "unknown builtin function"};
}
// 1f9a4b57-2c1d-4a75-9a17-6b8b4b0f2a63 end

// 68f38180-f921-478c-8a50-bf9277209c72
/// The numeric type names TYPEP answers. Every number `cl` has is a
/// rational, so NUMBER, REAL and RATIONAL each hold of exactly the
/// rationals, which INTEGER and RATIO divide, and FIXNUM and BIGNUM divide
/// the integers; the float steps add the types that tell the rest apart.
/// SIGNED-BYTE is INTEGER, UNSIGNED-BYTE the integers that are not
/// negative, and BIT zero and one; their compound forms, with a size, are
/// not type specifiers `cl` has.
inline constexpr std::array<std::string_view, 15> numeric_type_names{
    "NUMBER", "REAL",         "RATIONAL",      "INTEGER",      "FIXNUM",
    "BIGNUM", "RATIO",        "UNSIGNED-BYTE", "SIGNED-BYTE",  "BIT",
    "FLOAT",  "SINGLE-FLOAT", "SHORT-FLOAT",   "DOUBLE-FLOAT", "LONG-FLOAT"};

/// TYPEP for a type specifier that is one of @ref numeric_type_names, or
/// nothing if @p specifier is not one of them.
template <class Symbols>
[[nodiscard]] constexpr auto numeric_typep(value const &object,
                                           value const &specifier,
                                           Symbols const &symbols)
    -> std::optional<bool> {
    if (!std::ranges::any_of(numeric_type_names, [&](std::string_view name) {
            return names_standard(specifier, name, symbols);
        })) {
        return std::nullopt;
    }
    if (names_standard(specifier, "FIXNUM", symbols)) {
        return detail::is_fixnum(object);
    }
    if (names_standard(specifier, "BIGNUM", symbols)) {
        return detail::is_bignum(object);
    }
    if (names_standard(specifier, "RATIO", symbols)) {
        return detail::is_ratio(object);
    }
    if (names_standard(specifier, "INTEGER", symbols) ||
        names_standard(specifier, "SIGNED-BYTE", symbols)) {
        return detail::is_integer(object);
    }
    if (names_standard(specifier, "UNSIGNED-BYTE", symbols)) {
        return detail::is_natural(object);
    }
    if (names_standard(specifier, "BIT", symbols)) {
        auto const *bit = std::get_if<value_fixnum>(&object);
        return bit != nullptr && (bit->value == 0 || bit->value == 1);
    }
    if (names_standard(specifier, "FLOAT", symbols)) {
        return detail::is_float(object);
    }
    if (names_standard(specifier, "SINGLE-FLOAT", symbols) ||
        names_standard(specifier, "SHORT-FLOAT", symbols)) {
        return std::holds_alternative<value_single_float>(object);
    }
    if (names_standard(specifier, "DOUBLE-FLOAT", symbols) ||
        names_standard(specifier, "LONG-FLOAT", symbols)) {
        return std::holds_alternative<value_double_float>(object);
    }
    if (names_standard(specifier, "RATIONAL", symbols)) {
        return detail::is_rational(object);
    }
    return detail::is_real(object);
}

/// Returns the float format COERCE converts @p object to for the type
/// specifier @p specifier, if it names a float type: FLOAT keeps a float's
/// own format and makes a rational a single-float.
template <class Symbols>
[[nodiscard]] constexpr auto coerce_format(value const &object,
                                           value const &specifier,
                                           Symbols const &symbols)
    -> std::optional<float_format> {
    if (names_standard(specifier, "FLOAT", symbols)) {
        return detail::float_of(object)
            .transform([](floating const &x) { return x.format(); })
            .value_or(float_format::single);
    }
    if (names_standard(specifier, "SINGLE-FLOAT", symbols) ||
        names_standard(specifier, "SHORT-FLOAT", symbols)) {
        return float_format::single;
    }
    if (names_standard(specifier, "DOUBLE-FLOAT", symbols) ||
        names_standard(specifier, "LONG-FLOAT", symbols)) {
        return float_format::double_;
    }
    return std::nullopt;
}

// 2a2be073-ab85-4dbd-b7dd-de4092adb429
/// The type specifiers TYPEP answers by the kind of object, beside the
/// numeric types and the condition types.
enum class object_type : unsigned char {
    list,
    cons,
    null,
    symbol,
    keyword,
    boolean,
    character,
    string,
    simple_string,
    vector,
    simple_vector,
    array,
    simple_array,
    sequence,
    function,
    atom,
    restart,
    stream,
    string_stream
};

/// Each @ref object_type and the standard symbol that names it.
inline constexpr std::array<std::pair<std::string_view, object_type>, 19>
    object_type_names{{{"LIST", object_type::list},
                       {"CONS", object_type::cons},
                       {"NULL", object_type::null},
                       {"SYMBOL", object_type::symbol},
                       {"KEYWORD", object_type::keyword},
                       {"BOOLEAN", object_type::boolean},
                       {"CHARACTER", object_type::character},
                       {"STRING", object_type::string},
                       {"SIMPLE-STRING", object_type::simple_string},
                       {"VECTOR", object_type::vector},
                       {"SIMPLE-VECTOR", object_type::simple_vector},
                       {"ARRAY", object_type::array},
                       {"SIMPLE-ARRAY", object_type::simple_array},
                       {"SEQUENCE", object_type::sequence},
                       {"FUNCTION", object_type::function},
                       {"ATOM", object_type::atom},
                       {"RESTART", object_type::restart},
                       {"STREAM", object_type::stream},
                       {"STRING-STREAM", object_type::string_stream}}};

/// Returns true if @p v is a keyword: a symbol whose name the reader kept
/// with its leading colon.
template <class Symbols>
[[nodiscard]] constexpr auto is_keyword(value const &v, Symbols const &symbols)
    -> bool {
    auto const *named = std::get_if<value_symbol>(&v);
    return named != nullptr && symbols.name(named->id).starts_with(':');
}

/// Returns true if @p object is of the type @p type.
///
/// Every string and vector `cl` makes is simple, so the simple types hold
/// of exactly what their general ones do; a string is a vector and an
/// array, and a vector is a simple vector only if it is not a string.
/// Every stream is a string output stream.
template <class Symbols>
[[nodiscard]] constexpr auto
holds_object_type(value const &object, object_type type, standard_symbols known,
                  Symbols const &symbols) -> bool {
    bool const null = is_false(object, known);
    bool const text = std::holds_alternative<value_string>(object);
    bool const array = detail::is_vector(object);
    switch (type) {
    case object_type::list:
        return null || detail::is_cons(object);
    case object_type::cons:
        return detail::is_cons(object);
    case object_type::null:
        return null;
    case object_type::symbol:
        return std::holds_alternative<value_symbol>(object);
    case object_type::keyword:
        return is_keyword(object, symbols);
    case object_type::boolean:
        return null || is_symbol(object, known.t);
    case object_type::character:
        return detail::is_character(object);
    case object_type::string:
    case object_type::simple_string:
        return text;
    case object_type::vector:
    case object_type::array:
    case object_type::simple_array:
        return array;
    case object_type::simple_vector:
        return std::holds_alternative<value_vector>(object);
    case object_type::sequence:
        return null || detail::is_cons(object) || array;
    case object_type::function:
        return std::holds_alternative<value_function>(object);
    case object_type::atom:
        return !detail::is_cons(object);
    case object_type::restart:
        return std::holds_alternative<value_restart>(object);
    case object_type::stream:
    case object_type::string_stream:
        return std::holds_alternative<value_stream>(object);
    }
    return false;
}

/// TYPEP for a type specifier that is one of @ref object_type_names, or
/// nothing if @p specifier is not one of them.
template <class Symbols>
[[nodiscard]] constexpr auto
object_typep(value const &object, value const &specifier,
             standard_symbols known, Symbols const &symbols)
    -> std::optional<bool> {
    auto const found =
        std::ranges::find_if(object_type_names, [&](auto const &entry) {
            return names_standard(specifier, entry.first, symbols);
        });
    if (found == object_type_names.end()) {
        return std::nullopt;
    }
    return holds_object_type(object, found->second, known, symbols);
}

/// Returns the name of the type TYPE-OF answers for @p object.
///
/// Each name is a symbol TYPEP answers, so `(typep x (type-of x))` holds
/// of every object. The names are the plainest CLHS allows: SBCL answers
/// compound specifiers for integers, strings and vectors, STANDARD-CHAR for
/// most characters and COMPILED-FUNCTION for functions (DIV-0050).
template <class Symbols>
[[nodiscard]] constexpr auto type_name_of(value const &object,
                                          standard_symbols known,
                                          Symbols const &symbols)
    -> std::string_view {
    if (auto const *condition = std::get_if<value_condition>(&object)) {
        return condition_types[static_cast<int>(condition->type)].name;
    }
    if (std::holds_alternative<value_symbol>(object)) {
        if (is_false(object, known)) {
            return "NULL";
        }
        if (is_symbol(object, known.t)) {
            return "BOOLEAN";
        }
        return is_keyword(object, symbols) ? "KEYWORD" : "SYMBOL";
    }
    // The rest are named by their kind alone, in the order of @ref value's
    // alternatives; a condition and a symbol were answered above.
    constexpr std::array<std::string_view, std::variant_size_v<value>> names{
        "FIXNUM",        "CHARACTER",    "SYMBOL", "SIMPLE-STRING",
        "CONS",          "FUNCTION",     "",       "RESTART",
        "SIMPLE-VECTOR", "BIGNUM",       "RATIO",  "SINGLE-FLOAT",
        "DOUBLE-FLOAT",  "STRING-STREAM"};
    return names[object.index()];
}
// 2a2be073-ab85-4dbd-b7dd-de4092adb429 end

/// The kinds of sequence MAP, COERCE and CONCATENATE can make.
enum class sequence_shape : unsigned char {
    list,   ///< A fresh list.
    vector, ///< A fresh simple vector.
    string  ///< A fresh string, whose elements must be characters.
};

/// Returns the kind of sequence the type specifier @p specifier asks MAP,
/// COERCE or CONCATENATE to make, if it is LIST, VECTOR, SIMPLE-VECTOR,
/// STRING or SIMPLE-STRING.
template <class Symbols>
[[nodiscard]] constexpr auto sequence_shape_named(value const &specifier,
                                                  Symbols const &symbols)
    -> std::optional<sequence_shape> {
    if (names_standard(specifier, "LIST", symbols)) {
        return sequence_shape::list;
    }
    if (names_standard(specifier, "VECTOR", symbols) ||
        names_standard(specifier, "SIMPLE-VECTOR", symbols)) {
        return sequence_shape::vector;
    }
    if (names_standard(specifier, "STRING", symbols) ||
        names_standard(specifier, "SIMPLE-STRING", symbols)) {
        return sequence_shape::string;
    }
    return std::nullopt;
}

/// Returns the type argument @p position of a numeric function must have:
/// an integer for EVENP, ODDP and the integer functions, an integer that is
/// not negative for ISQRT and the index of LOGBITP, a real for the
/// functions that order numbers or round them, and a number for the rest.
[[nodiscard]] constexpr auto numeric_argument_type(builtin_op op,
                                                   std::size_t position)
    -> std::string_view {
    switch (op) {
    case builtin_op::isqrt:
        return "UNSIGNED-BYTE";
    case builtin_op::logbitp:
        return position == 0 ? "UNSIGNED-BYTE" : "INTEGER";
    case builtin_op::expt:
    case builtin_op::signum:
        return "NUMBER";
    case builtin_op::float_:
        return position == 0 ? "REAL" : "FLOAT";
    case builtin_op::evenp:
    case builtin_op::oddp:
        return "INTEGER";
    case builtin_op::scale_float:
        return position == 0 ? "FLOAT" : "INTEGER";
    case builtin_op::decode_float:
    case builtin_op::integer_decode_float:
    case builtin_op::float_sign:
    case builtin_op::float_digits:
    case builtin_op::float_precision:
    case builtin_op::float_radix:
        return "FLOAT";
    case builtin_op::ffloor:
    case builtin_op::fceiling:
    case builtin_op::ftruncate:
    case builtin_op::fround:
        return "REAL";
    case builtin_op::numerator:
    case builtin_op::denominator:
        return "RATIONAL";
    case builtin_op::rational:
    case builtin_op::rationalize:
    case builtin_op::less:
    case builtin_op::greater:
    case builtin_op::less_equal:
    case builtin_op::greater_equal:
    case builtin_op::min:
    case builtin_op::max:
    case builtin_op::plusp:
    case builtin_op::minusp:
        return "REAL";
    default:
        if (is_integer_function(op)) {
            return "INTEGER";
        }
        return rounding_of(op) ? "REAL" : "NUMBER";
    }
}

/// Returns the condition type a numeric function signals when it fails on
/// numbers, if @p op is one: `division-by-zero` for a zero divisor, and
/// `floating-point-overflow` or `floating-point-invalid-operation` for a
/// float result too large or undefined. Any other failure on rationals is
/// the digit pool or the heap filling up, a capacity failure, and stays a
/// plain error, and so does a power whose result would be complex.
///
/// Like @ref argument_type_failure, this reads the arguments again rather
/// than the diagnostic. The machine asks it only after a type failure has
/// been ruled out, so every argument is a number.
template <class Args, class Heap>
[[nodiscard]] constexpr auto arithmetic_failure(builtin_op op, Args const &args,
                                                Heap const &store)
    -> std::optional<condition_type> {
    if (!is_numeric(op) || !std::ranges::all_of(args, detail::is_real)) {
        return std::nullopt;
    }
    if (detail::computes_with_floats(op, args)) {
        // A float computation reads the heap and never writes it, so asking
        // it again gives the same failure.
        auto const computed = detail::compute_float(op, args, store);
        if (computed) {
            return std::nullopt;
        }
        switch (computed.error()) {
        case float_trap::overflow:
            return condition_type::floating_point_overflow;
        case float_trap::invalid_operation:
            return condition_type::floating_point_invalid_operation;
        case float_trap::division_by_zero:
            return condition_type::division_by_zero;
        case float_trap::complex_result:
            break;
        }
        return std::nullopt;
    }
    bool const divides = op == builtin_op::divide || rounding_of(op);
    if (divides && detail::divides_by_zero(op, args)) {
        return condition_type::division_by_zero;
    }
    // Zero to a negative power divides one by zero.
    if (op == builtin_op::expt && detail::is_zero(args[0]) &&
        !detail::is_natural(args[1])) {
        return condition_type::division_by_zero;
    }
    return std::nullopt;
}
// 68f38180-f921-478c-8a50-bf9277209c72 end

// 9e322aed-e59f-4c25-9c43-3412585a32df
/// An argument a builtin rejected for its type, and the name of the type it
/// should have had.
struct type_failure {
    value datum{};               ///< The rejected argument.
    std::string_view expected{}; ///< The type's symbol name.
};

/// Returns the argument whose type made @p op fail on @p args, if a type is
/// why it failed.
///
/// The machine asks this after @ref apply_builtin has reported an error, to
/// signal a `type-error` that names the offending argument. It reads the
/// arguments again rather than the diagnostic, because a diagnostic is
/// text for a person. A failure that is not about one argument's type, such
/// as a list that does not end in `nil`, yields nothing and stays a plain
/// error. The heap @p store is read for the length of a list whose bounds
/// were out of range.
template <class Args, class Heap>
[[nodiscard]] constexpr auto
argument_type_failure(builtin_op op, Args const &args, Heap const &store,
                      standard_symbols known) -> std::optional<type_failure> {
    auto const is_list = [known](value const &v) {
        return is_false(v, known) || detail::is_cons(v);
    };
    if (auto const slot = slot_read_by(op)) {
        auto const owner = condition_slots[static_cast<int>(*slot)].owner;
        return type_failure{args[0],
                            condition_types[static_cast<int>(owner)].name};
    }
    if (is_numeric(op)) {
        auto const bad = detail::unfit_numeric_argument(op, args);
        if (!bad) {
            return std::nullopt;
        }
        return type_failure{args[*bad], numeric_argument_type(op, *bad)};
    }
    switch (op) {
    case builtin_op::car:
    case builtin_op::cdr:
    case builtin_op::values_list:
    case builtin_op::first:
    case builtin_op::second:
    case builtin_op::third:
    case builtin_op::fourth:
    case builtin_op::fifth:
    case builtin_op::sixth:
    case builtin_op::seventh:
    case builtin_op::eighth:
    case builtin_op::ninth:
    case builtin_op::tenth:
    case builtin_op::rest:
    case builtin_op::last:
    case builtin_op::copy_list:
        if (is_list(args[0])) {
            if (op == builtin_op::last && args.size() > 1 &&
                !detail::as_index(args[1])) {
                return type_failure{args[1], "UNSIGNED-BYTE"};
            }
            return std::nullopt;
        }
        return type_failure{args[0], "LIST"};
    case builtin_op::nth:
    case builtin_op::nthcdr:
        if (!detail::as_index(args[0])) {
            return type_failure{args[0], "UNSIGNED-BYTE"};
        }
        if (is_false(args[1], known) || detail::is_cons(args[1])) {
            return std::nullopt;
        }
        return type_failure{args[1], "LIST"};
    case builtin_op::nconc: {
        auto const lists =
            args | std::views::take(std::max(args.size() - 1, 0));
        auto const bad = std::ranges::find_if_not(lists, is_list);
        if (bad == std::ranges::end(lists)) {
            return std::nullopt;
        }
        return type_failure{*bad, "LIST"};
    }
    case builtin_op::pairlis: {
        auto const lists = args | std::views::take(2);
        auto const bad = std::ranges::find_if_not(lists, is_list);
        if (bad == std::ranges::end(lists)) {
            return std::nullopt;
        }
        return type_failure{*bad, "LIST"};
    }
    case builtin_op::rplaca:
    case builtin_op::rplacd:
        if (detail::is_cons(args[0])) {
            return std::nullopt;
        }
        return type_failure{args[0], "CONS"};
    case builtin_op::reverse:
    case builtin_op::nreverse:
        if (detail::is_sequence(args[0], known)) {
            return std::nullopt;
        }
        return type_failure{args[0], "SEQUENCE"};
    case builtin_op::elt:
        if (!detail::is_sequence(args[0], known)) {
            return type_failure{args[0], "SEQUENCE"};
        }
        return type_failure{args[1], "INTEGER"};
    case builtin_op::subseq: {
        if (!detail::is_sequence(args[0], known)) {
            return type_failure{args[0], "SEQUENCE"};
        }
        if (detail::subseq_bounds(store, args, known)) {
            return std::nullopt;
        }
        // A start that is no index, or is past the length, is the one at
        // fault; otherwise the end is.
        int const length = detail::sequence_length(store, args[0]);
        auto const start = detail::as_index(args[1]);
        if (!start || *start > length) {
            return type_failure{args[1], "INTEGER"};
        }
        return type_failure{args[2], "INTEGER"};
    }
    case builtin_op::svref:
        if (!std::holds_alternative<value_vector>(args[0])) {
            return type_failure{args[0], "SIMPLE-VECTOR"};
        }
        return type_failure{args[1], "INTEGER"};
    case builtin_op::aref:
        if (!detail::is_vector(args[0])) {
            return type_failure{args[0], "ARRAY"};
        }
        return type_failure{args[1], "INTEGER"};
    case builtin_op::length:
    case builtin_op::copy_seq:
        if (detail::is_sequence(args[0], known)) {
            return std::nullopt;
        }
        return type_failure{args[0], "SEQUENCE"};
    case builtin_op::code_char:
        if (detail::as_index(args[0])) {
            return std::nullopt;
        }
        return type_failure{args[0], "INTEGER"};
    case builtin_op::char_:
    case builtin_op::schar:
        if (!std::holds_alternative<value_string>(args[0])) {
            return type_failure{args[0], "STRING"};
        }
        return type_failure{args[1], "INTEGER"};
    case builtin_op::digit_char_p:
        if (!detail::is_character(args[0])) {
            return type_failure{args[0], "CHARACTER"};
        }
        return type_failure{args[1], "INTEGER"};
    case builtin_op::set_elt:
    case builtin_op::set_svref:
    case builtin_op::set_aref:
    case builtin_op::set_char: {
        if (!detail::stores_into(op, args[0], known)) {
            constexpr std::array<std::string_view, 4> expected{
                "SEQUENCE", "SIMPLE-VECTOR", "ARRAY", "STRING"};
            return type_failure{
                args[0], expected[static_cast<int>(op) -
                                  static_cast<int>(builtin_op::set_elt)]};
        }
        auto const index = detail::as_index(args[1]);
        if (!index || *index >= detail::sequence_length(store, args[0])) {
            return type_failure{args[1], "INTEGER"};
        }
        return type_failure{args[2], "CHARACTER"};
    }
    case builtin_op::restart_name:
        if (std::holds_alternative<value_restart>(args[0])) {
            return std::nullopt;
        }
        return type_failure{args[0], "RESTART"};
    default:
        if (detail::handles_text(op)) {
            auto const bad =
                std::ranges::find_if_not(args, detail::is_character);
            if (bad != std::ranges::end(args)) {
                return type_failure{*bad, "CHARACTER"};
            }
        }
        return std::nullopt;
    }
}
// 9e322aed-e59f-4c25-9c43-3412585a32df end

} // namespace smd::cl::eval

#endif
