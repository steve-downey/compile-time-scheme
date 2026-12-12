// src/smd/cl/eval/builtin.hpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_BUILTIN_HPP
#define SRC_SMD_CL_EVAL_BUILTIN_HPP

#include <smd/cl/eval/heap.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/fold_left_short.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/result_instances.hpp>
#include <smd/cl/symbol/symbol_id.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace smd::cl::eval {

/// A function the evaluator implements itself.
///
/// A builtin lives in a symbol's function slot exactly as a closure does
/// (decision D12), so `car` is not a special case in the call path — it is
/// a symbol whose function slot happens to hold one of these. That is also
/// why redefining one is not a language question the evaluator has to
/// answer: `(defun car ...)` overwrites the slot like any other.
enum class builtin_op : unsigned char {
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
    numeric_equal, ///< `(= number...)`
    less,          ///< `(< number...)`
    greater,       ///< `(> number...)`
    funcall,       ///< Invoked by the machine, without C++ recursion.
    apply,         ///< Spreads a proper list and schedules another call.
    values,        ///< `(values object...)`: returns each argument.
    values_list    ///< `(values-list list)`: returns each element.
};

/// One builtin's ANSI name, spelled as the reader's `:upcase` read case
/// leaves it, and the operation it names.
struct builtin_entry {
    std::string_view name{}; ///< The symbol name to install it under.
    builtin_op op{};         ///< What it does.

    // HIDDEN FRIEND
    friend constexpr auto operator==(builtin_entry, builtin_entry)
        -> bool = default;
};

// 9c1c6a0d-3a34-4b0f-9b6a-0a4a9f2d5e10
/// Every builtin, as name/operation pairs; the interpreter installs these
/// into function slots before it runs anything.
inline constexpr std::array<builtin_entry, 24> builtins{{
    {"APPEND", builtin_op::append},   {"GENSYM", builtin_op::gensym},
    {"FUNCALL", builtin_op::funcall}, {"APPLY", builtin_op::apply},
    {"CAR", builtin_op::car},         {"CDR", builtin_op::cdr},
    {"CONS", builtin_op::cons},       {"LIST", builtin_op::list},
    {"NULL", builtin_op::null},       {"NOT", builtin_op::not_},
    {"EQ", builtin_op::eq},           {"EQL", builtin_op::eql},
    {"ATOM", builtin_op::atom},       {"CONSP", builtin_op::consp},
    {"SYMBOLP", builtin_op::symbolp}, {"LENGTH", builtin_op::length},
    {"+", builtin_op::add},           {"-", builtin_op::subtract},
    {"*", builtin_op::multiply},      {"=", builtin_op::numeric_equal},
    {"<", builtin_op::less},          {">", builtin_op::greater},
    {"VALUES", builtin_op::values},   {"VALUES-LIST", builtin_op::values_list},
}};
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
/// Interns `NIL`, `T` and every builtin's name into @p symbols, and puts
/// each builtin in the function slot of its own symbol.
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
    return foundation::and_then(
        symbol::intern_checked(symbols, "NIL"),
        [&symbols](symbol::symbol_id nil) {
            return foundation::and_then(
                symbol::intern_checked(symbols, "T"),
                [&symbols, nil](symbol::symbol_id t) {
                    return foundation::fold_left_short(
                        builtins, standard_symbols{nil, t},
                        [&symbols](standard_symbols known, builtin_entry entry)
                            -> foundation::result<standard_symbols> {
                            return foundation::and_then(
                                symbol::intern_checked(symbols, entry.name),
                                [&symbols, known,
                                 op = entry.op](symbol::symbol_id id)
                                    -> foundation::result<standard_symbols> {
                                    symbols.set_function(id,
                                                         function_binding{op});
                                    return known;
                                });
                        });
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

/// Returns true if @p v is a fixnum.
[[nodiscard]] constexpr auto is_fixnum(value const &v) -> bool {
    return std::holds_alternative<value_fixnum>(v);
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

/// Applies an arithmetic or comparison operation to @p args.
///
/// Every one of these needs its arguments to be numbers, so the check is
/// made once here and the operations below see a range of `int`.
template <class Args>
[[nodiscard]] constexpr auto apply_numeric(builtin_op op, Args const &args,
                                           standard_symbols known) -> outcome {
    if (!std::ranges::all_of(args, is_fixnum)) {
        return foundation::parse_error{{}, "argument must be a number"};
    }
    auto const numbers = args | std::views::transform([](value const &v) {
                             return std::get<value_fixnum>(v).value;
                         });
    // Ordering is "no adjacent pair out of order", which is n-ary in ANSI
    // and reads as one algorithm rather than a chain of special cases.
    auto const ordered = [&numbers](auto violation) {
        return std::ranges::adjacent_find(numbers, violation) ==
               std::ranges::end(numbers);
    };
    switch (op) {
    case builtin_op::add:
        return outcome{value{value_fixnum{
            std::ranges::fold_left(numbers, 0, std::plus<int>{})}}};
    case builtin_op::multiply:
        return outcome{value{value_fixnum{
            std::ranges::fold_left(numbers, 1, std::multiplies<int>{})}}};
    case builtin_op::subtract:
        if (!arity_ok(args, 1, -1)) {
            return foundation::parse_error{{}, "- needs at least one argument"};
        }
        if (args.size() == 1) {
            return outcome{value{value_fixnum{-numbers.front()}}};
        }
        return outcome{value{value_fixnum{
            std::ranges::fold_left(numbers | std::views::drop(1),
                                   numbers.front(), std::minus<int>{})}}};
    case builtin_op::numeric_equal:
    case builtin_op::less:
    case builtin_op::greater:
        if (!arity_ok(args, 1, -1)) {
            return foundation::parse_error{
                {}, "a numeric comparison needs at least one argument"};
        }
        if (op == builtin_op::numeric_equal) {
            return outcome{
                boolean_value(ordered(std::ranges::not_equal_to{}), known)};
        }
        if (op == builtin_op::less) {
            return outcome{
                boolean_value(ordered(std::ranges::greater_equal{}), known)};
        }
        return outcome{
            boolean_value(ordered(std::ranges::less_equal{}), known)};
    default:
        break;
    }
    return foundation::parse_error{{}, "not a numeric operation"};
}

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
    auto const wrong_arity = foundation::parse_error{
        {}, "wrong number of arguments to a builtin function"};
    switch (op) {
    case builtin_op::gensym:
    case builtin_op::funcall:
    case builtin_op::apply:
        return foundation::parse_error{{},
                                       "function requires machine invocation"};
    case builtin_op::car:
        if (!detail::arity_ok(args, 1, 1)) {
            return wrong_arity;
        }
        return detail::cons_half(store, args[0], known,
                                 [](cons_cell const &c) { return c.car; });
    case builtin_op::cdr:
        if (!detail::arity_ok(args, 1, 1)) {
            return wrong_arity;
        }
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
        if (!detail::arity_ok(args, 2, 2)) {
            return wrong_arity;
        }
        return to_outcome(store.cons(args[0], args[1]));
    case builtin_op::list:
        return detail::make_list(store, args, known);
    case builtin_op::null:
    case builtin_op::not_:
        if (!detail::arity_ok(args, 1, 1)) {
            return wrong_arity;
        }
        return outcome{boolean_value(is_false(args[0], known), known)};
    case builtin_op::eq:
    case builtin_op::eql:
        // The two coincide today, and not for the pivot's reason. DIV-0002
        // had them coincide because both were string comparison on a symbol
        // name. Here identity is real — an id, a cell index, a pool offset —
        // and every number that exists is an immediate, so there is nothing
        // yet for which `eql` is the weaker test. Boxed numbers are what
        // separates them, and boxed numbers are D19's later lanes.
        if (!detail::arity_ok(args, 2, 2)) {
            return wrong_arity;
        }
        return outcome{boolean_value(args[0] == args[1], known)};
    case builtin_op::atom:
        if (!detail::arity_ok(args, 1, 1)) {
            return wrong_arity;
        }
        return outcome{boolean_value(!detail::is_cons(args[0]), known)};
    case builtin_op::consp:
        if (!detail::arity_ok(args, 1, 1)) {
            return wrong_arity;
        }
        return outcome{boolean_value(detail::is_cons(args[0]), known)};
    case builtin_op::symbolp:
        if (!detail::arity_ok(args, 1, 1)) {
            return wrong_arity;
        }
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
        if (!detail::arity_ok(args, 1, 1)) {
            return wrong_arity;
        }
        return detail::spread_list(store, args[0], known);
    case builtin_op::length:
        if (!detail::arity_ok(args, 1, 1)) {
            return wrong_arity;
        }
        if (!is_false(args[0], known) && !detail::is_cons(args[0])) {
            return foundation::parse_error{{}, "argument must be a list"};
        }
        return outcome{value{value_fixnum{
            static_cast<int>(std::ranges::distance(store.list(args[0])))}}};
    case builtin_op::add:
    case builtin_op::subtract:
    case builtin_op::multiply:
    case builtin_op::numeric_equal:
    case builtin_op::less:
    case builtin_op::greater:
        return detail::apply_numeric(op, args, known);
    }
    return foundation::parse_error{{}, "unknown builtin function"};
}
// 1f9a4b57-2c1d-4a75-9a17-6b8b4b0f2a63 end

} // namespace smd::cl::eval

#endif
