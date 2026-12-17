// src/smd/cl/eval/builtin.hpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_BUILTIN_HPP
#define SRC_SMD_CL_EVAL_BUILTIN_HPP

#include <smd/cl/eval/condition.hpp>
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
    numeric_equal,    ///< `(= number...)`
    less,             ///< `(< number...)`
    greater,          ///< `(> number...)`
    funcall,          ///< Invoked by the machine, without C++ recursion.
    apply,            ///< Spreads a proper list and schedules another call.
    values,           ///< `(values object...)`: returns each argument.
    values_list,      ///< `(values-list list)`: returns each element.
    signal,           ///< Signals a condition; invoked by the machine.
    error,            ///< Signals an error; invoked by the machine.
    warn,             ///< Signals a warning; invoked by the machine.
    handler_bind,     ///< Runs a thunk with a handler cluster established.
    make_condition,   ///< `(make-condition type initarg...)`
    typep,            ///< `(typep object type)`, for condition types.
    format_control,   ///< `(simple-condition-format-control condition)`
    format_arguments, ///< `(simple-condition-format-arguments condition)`
    datum,            ///< `(type-error-datum condition)`
    expected_type,    ///< `(type-error-expected-type condition)`
    name,             ///< `(cell-error-name condition)`
    restart_bind,     ///< Runs a thunk with a restart cluster established.
    compute_restarts, ///< `(compute-restarts [condition])`
    find_restart,     ///< `(find-restart identifier [condition])`
    invoke_restart,   ///< `(invoke-restart restart argument...)`
    restart_name,     ///< `(restart-name restart)`
    abort,            ///< `(abort [condition])`
    continue_,        ///< `(continue [condition])`
    muffle_warning,   ///< `(muffle-warning [condition])`
    store_value,      ///< `(store-value value [condition])`
    use_value,        ///< `(use-value value [condition])`
    cerror,           ///< `(cerror continue-format-control datum argument...)`
    equal,            ///< `(equal a b)`; compares structure on the machine.
    first,            ///< `(first list)`; FIRST through TENTH are adjacent.
    second,           ///< `(second list)`
    third,            ///< `(third list)`
    fourth,           ///< `(fourth list)`
    fifth,            ///< `(fifth list)`
    sixth,            ///< `(sixth list)`
    seventh,          ///< `(seventh list)`
    eighth,           ///< `(eighth list)`
    ninth,            ///< `(ninth list)`
    tenth,            ///< `(tenth list)`
    rest,             ///< `(rest list)`
    nth,              ///< `(nth n list)`
    nthcdr,           ///< `(nthcdr n list)`
    last,             ///< `(last list [n])`
    list_star,        ///< `(list* object... list)`
    copy_list,        ///< `(copy-list list)`
    reverse,          ///< `(reverse list)`
    member,           ///< `(member item list &key test test-not key)`
    assoc,            ///< `(assoc item alist &key test test-not key)`
    rassoc,           ///< `(rassoc item alist &key test test-not key)`
    mapcar,           ///< `(mapcar function list...)`
    mapc,             ///< `(mapc function list...)`
    mapcan,           ///< `(mapcan function list...)`
    maplist,          ///< `(maplist function list...)`
    mapl,             ///< `(mapl function list...)`
    reduce,           ///< `(reduce function list &key ...)`
    find,             ///< `(find item list &key ...)`
    find_if,          ///< `(find-if predicate list &key ...)`
    position,         ///< `(position item list &key ...)`
    position_if,      ///< `(position-if predicate list &key ...)`
    count,            ///< `(count item list &key ...)`
    count_if,         ///< `(count-if predicate list &key ...)`
    remove,           ///< `(remove item list &key ...)`
    remove_if,        ///< `(remove-if predicate list &key ...)`
    remove_if_not     ///< `(remove-if-not predicate list &key ...)`
};

/// Returns true if @p op walks a list and calls a function the program
/// passes it, and so runs on the machine as a sequence of states.
[[nodiscard]] constexpr auto walks_list(builtin_op op) -> bool {
    return static_cast<int>(op) >= static_cast<int>(builtin_op::member);
}

/// Returns true if @p op is one of the MAP functions, which walk one or
/// more lists in step and take no keyword arguments.
[[nodiscard]] constexpr auto maps_lists(builtin_op op) -> bool {
    return static_cast<int>(op) >= static_cast<int>(builtin_op::mapcar) &&
           static_cast<int>(op) <= static_cast<int>(builtin_op::mapl);
}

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
};

// 17133e21-d839-407d-ae6e-5d4c824ff450
/// Returns how many arguments @p op takes.
///
/// Both @ref apply_builtin and the machine check a call against this one
/// table, so a builtin's arity is stated once: the machine signals a
/// `program-error` from it, and a direct call to @ref apply_builtin reports
/// the same failure as a diagnosed error.
[[nodiscard]] constexpr auto arity_of(builtin_op op) -> builtin_arity {
    switch (op) {
    case builtin_op::cons:
    case builtin_op::eq:
    case builtin_op::eql:
    case builtin_op::equal:
    case builtin_op::nth:
    case builtin_op::nthcdr:
    case builtin_op::handler_bind:
    case builtin_op::restart_bind:
        return {2, 2};
    case builtin_op::typep:
        return {2, 3};
    case builtin_op::gensym:
    case builtin_op::compute_restarts:
    case builtin_op::abort:
    case builtin_op::continue_:
    case builtin_op::muffle_warning:
        return {0, 1};
    case builtin_op::find_restart:
    case builtin_op::store_value:
    case builtin_op::use_value:
    case builtin_op::last:
        return {1, 2};
    case builtin_op::append:
    case builtin_op::list:
    case builtin_op::add:
    case builtin_op::multiply:
    case builtin_op::values:
        return {0, -1};
    case builtin_op::subtract:
    case builtin_op::numeric_equal:
    case builtin_op::less:
    case builtin_op::greater:
    case builtin_op::funcall:
    case builtin_op::signal:
    case builtin_op::error:
    case builtin_op::warn:
    case builtin_op::make_condition:
    case builtin_op::invoke_restart:
    case builtin_op::list_star:
        return {1, -1};
    case builtin_op::apply:
    case builtin_op::cerror:
        return {2, -1};
    default:
        return walks_list(op) ? builtin_arity{2, -1} : builtin_arity{1, 1};
    }
}

/// Returns the diagnostic for a call to @p op with the wrong number of
/// arguments.
[[nodiscard]] constexpr auto arity_message(builtin_op op) -> char const * {
    switch (op) {
    case builtin_op::gensym:
        return "wrong number of arguments to gensym";
    case builtin_op::subtract:
        return "- needs at least one argument";
    case builtin_op::numeric_equal:
    case builtin_op::less:
    case builtin_op::greater:
        return "a numeric comparison needs at least one argument";
    case builtin_op::funcall:
    case builtin_op::apply:
        return "wrong number of arguments";
    default:
        return "wrong number of arguments to a builtin function";
    }
}
// 17133e21-d839-407d-ae6e-5d4c824ff450 end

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
inline constexpr std::array<builtin_entry, 82> builtins{{
    {"APPEND", builtin_op::append},
    {"GENSYM", builtin_op::gensym},
    {"FUNCALL", builtin_op::funcall},
    {"APPLY", builtin_op::apply},
    {"CAR", builtin_op::car},
    {"CDR", builtin_op::cdr},
    {"CONS", builtin_op::cons},
    {"LIST", builtin_op::list},
    {"NULL", builtin_op::null},
    {"NOT", builtin_op::not_},
    {"EQ", builtin_op::eq},
    {"EQL", builtin_op::eql},
    {"ATOM", builtin_op::atom},
    {"CONSP", builtin_op::consp},
    {"SYMBOLP", builtin_op::symbolp},
    {"LENGTH", builtin_op::length},
    {"+", builtin_op::add},
    {"-", builtin_op::subtract},
    {"*", builtin_op::multiply},
    {"=", builtin_op::numeric_equal},
    {"<", builtin_op::less},
    {">", builtin_op::greater},
    {"VALUES", builtin_op::values},
    {"VALUES-LIST", builtin_op::values_list},
    {"SIGNAL", builtin_op::signal},
    {"ERROR", builtin_op::error},
    {"WARN", builtin_op::warn},
    {"%HANDLER-BIND", builtin_op::handler_bind},
    {"MAKE-CONDITION", builtin_op::make_condition},
    {"TYPEP", builtin_op::typep},
    {"SIMPLE-CONDITION-FORMAT-CONTROL", builtin_op::format_control},
    {"SIMPLE-CONDITION-FORMAT-ARGUMENTS", builtin_op::format_arguments},
    {"TYPE-ERROR-DATUM", builtin_op::datum},
    {"TYPE-ERROR-EXPECTED-TYPE", builtin_op::expected_type},
    {"CELL-ERROR-NAME", builtin_op::name},
    {"%RESTART-BIND", builtin_op::restart_bind},
    {"COMPUTE-RESTARTS", builtin_op::compute_restarts},
    {"FIND-RESTART", builtin_op::find_restart},
    {"INVOKE-RESTART", builtin_op::invoke_restart},
    {"RESTART-NAME", builtin_op::restart_name},
    {"ABORT", builtin_op::abort},
    {"CONTINUE", builtin_op::continue_},
    {"MUFFLE-WARNING", builtin_op::muffle_warning},
    {"STORE-VALUE", builtin_op::store_value},
    {"USE-VALUE", builtin_op::use_value},
    {"CERROR", builtin_op::cerror},
    {"EQUAL", builtin_op::equal},
    {"FIRST", builtin_op::first},
    {"SECOND", builtin_op::second},
    {"THIRD", builtin_op::third},
    {"FOURTH", builtin_op::fourth},
    {"FIFTH", builtin_op::fifth},
    {"SIXTH", builtin_op::sixth},
    {"SEVENTH", builtin_op::seventh},
    {"EIGHTH", builtin_op::eighth},
    {"NINTH", builtin_op::ninth},
    {"TENTH", builtin_op::tenth},
    {"REST", builtin_op::rest},
    {"NTH", builtin_op::nth},
    {"NTHCDR", builtin_op::nthcdr},
    {"LAST", builtin_op::last},
    {"LIST*", builtin_op::list_star},
    {"COPY-LIST", builtin_op::copy_list},
    {"REVERSE", builtin_op::reverse},
    {"MEMBER", builtin_op::member},
    {"ASSOC", builtin_op::assoc},
    {"RASSOC", builtin_op::rassoc},
    {"MAPCAR", builtin_op::mapcar},
    {"MAPC", builtin_op::mapc},
    {"MAPCAN", builtin_op::mapcan},
    {"MAPLIST", builtin_op::maplist},
    {"MAPL", builtin_op::mapl},
    {"REDUCE", builtin_op::reduce},
    {"FIND", builtin_op::find},
    {"FIND-IF", builtin_op::find_if},
    {"POSITION", builtin_op::position},
    {"POSITION-IF", builtin_op::position_if},
    {"COUNT", builtin_op::count},
    {"COUNT-IF", builtin_op::count_if},
    {"REMOVE", builtin_op::remove},
    {"REMOVE-IF", builtin_op::remove_if},
    {"REMOVE-IF-NOT", builtin_op::remove_if_not},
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
    default:
        break;
    }
    return foundation::parse_error{{}, "not a list operation"};
}
// bf37e5a5-9c27-4beb-90e2-d56317f2754e end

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
        if (args.size() == 1) {
            return outcome{value{value_fixnum{-numbers.front()}}};
        }
        return outcome{value{value_fixnum{
            std::ranges::fold_left(numbers | std::views::drop(1),
                                   numbers.front(), std::minus<int>{})}}};
    case builtin_op::numeric_equal:
    case builtin_op::less:
    case builtin_op::greater:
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
        // and every number that exists is an immediate, so there is nothing
        // yet for which `eql` is the weaker test. Boxed numbers are what
        // separates them, and boxed numbers are D19's later lanes.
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
    default:
        if (walks_list(op)) {
            return foundation::parse_error{
                {}, "function requires machine invocation"};
        }
        return detail::apply_list_operation(op, args, store, known);
    }
    return foundation::parse_error{{}, "unknown builtin function"};
}
// 1f9a4b57-2c1d-4a75-9a17-6b8b4b0f2a63 end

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
/// error.
template <class Args>
[[nodiscard]] constexpr auto
argument_type_failure(builtin_op op, Args const &args, standard_symbols known)
    -> std::optional<type_failure> {
    if (auto const slot = slot_read_by(op)) {
        auto const owner = condition_slots[static_cast<int>(*slot)].owner;
        return type_failure{args[0],
                            condition_types[static_cast<int>(owner)].name};
    }
    switch (op) {
    case builtin_op::car:
    case builtin_op::cdr:
    case builtin_op::length:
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
    case builtin_op::reverse:
        if (is_false(args[0], known) || detail::is_cons(args[0])) {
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
    case builtin_op::restart_name:
        if (std::holds_alternative<value_restart>(args[0])) {
            return std::nullopt;
        }
        return type_failure{args[0], "RESTART"};
    case builtin_op::add:
    case builtin_op::subtract:
    case builtin_op::multiply:
    case builtin_op::numeric_equal:
    case builtin_op::less:
    case builtin_op::greater: {
        auto const bad = std::ranges::find_if_not(args, detail::is_fixnum);
        if (bad == std::ranges::end(args)) {
            return std::nullopt;
        }
        return type_failure{*bad, "NUMBER"};
    }
    default:
        return std::nullopt;
    }
}
// 9e322aed-e59f-4c25-9c43-3412585a32df end

} // namespace smd::cl::eval

#endif
