// src/smd/cl/macroexpand/expand.test.cpp                          -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <smd/cl/macroexpand/expand.hpp>
#include <smd/cl/macroexpand/expand.hpp> // test 2nd include OK

#include <smd/cl/foundation/node_f.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/foundation/tagged_tree_schemes.hpp>
#include <smd/cl/printer/prin1.hpp>
#include <smd/cl/reader/read.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <ranges>
#include <string_view>
#include <variant>

namespace {
using table = smd::cl::symbol::symbol_table<int, int, int, 64, 512>;
using tree = smd::cl::reader::datum_tree<64, 16>;
constexpr auto expands(std::string_view source) -> bool {
    table symbols;
    auto const input = smd::cl::reader::read<64, 16>(source, symbols);
    return input.has_value() &&
           smd::cl::macroexpand::expand<128>(input.value(), symbols)
               .has_value();
}
constexpr auto unchanged_trees_are_identical() -> bool {
    table symbols;
    auto const input = smd::cl::reader::read<64, 16>(
        "(lambda (x) (quote ((or nil x))) x)", symbols);
    if (!input.has_value()) {
        return false;
    }
    auto const count = symbols.size();
    auto const result = smd::cl::macroexpand::expand(input.value(), symbols);
    return result.has_value() && count == symbols.size() &&
           result.value().root() == input.value().root() &&
           std::ranges::equal(result.value().nodes(), input.value().nodes());
}
} // namespace
TEST_CASE("ExpandTest - HeaderIsIdempotent") { REQUIRE(true); }
static_assert(unchanged_trees_are_identical());
TEST_CASE("ExpandTest - IdentityAndQuoteOpacity") {
    CHECK(unchanged_trees_are_identical());
}
static_assert(expands("(or nil (when t 7))"));
TEST_CASE("ExpandTest - NestedHostMacros") {
    CHECK(expands("(or nil (when t 7))"));
}

namespace {
constexpr auto leaf_code(smd::cl::reader::datum_atom const &atom) -> int {
    if (auto const *s = std::get_if<smd::cl::reader::datum_symbol>(&atom)) {
        return s->id.index() + 1000;
    }
    if (auto const *n = std::get_if<smd::cl::reader::datum_fixnum>(&atom)) {
        return n->value;
    }
    return -1;
}
constexpr auto expanded_layout_matches_shape_order() -> bool {
    table symbols;
    auto const input =
        smd::cl::reader::read<64, 16>("(or 1 (and 2 3))", symbols);
    auto const output =
        smd::cl::macroexpand::expand<128>(input.value(), symbols);
    if (!output.has_value()) {
        return false;
    }
    using trace = smd::cl::foundation::static_vector<int, 128>;
    auto const from_shape =
        smd::cl::foundation::cata<trace>(output.value(), [](auto const &layer) {
            if (auto const *leaf =
                    std::get_if<smd::cl::reader::datum_atom>(&layer)) {
                trace result;
                result.push_back(leaf_code(*leaf));
                return result;
            }
            using branch =
                smd::cl::foundation::branch_f<smd::cl::reader::datum_branch,
                                              trace, 16>;
            return std::ranges::fold_left(std::get<branch>(layer).children,
                                          trace{},
                                          [](trace result, trace const &child) {
                                              result.append_range(child);
                                              return result;
                                          });
        });
    auto from_layout =
        output.value().leaves() | std::views::transform(leaf_code);
    return output.value().is_children_before_parent() &&
           std::ranges::equal(from_shape, from_layout);
}
constexpr auto fresh_ids_do_not_capture_or_repeat() -> bool {
    table symbols;
    auto const input = smd::cl::reader::read<64, 16>(
        "(let ((or-temp 3)) (or nil or-temp))", symbols);
    auto const first =
        smd::cl::macroexpand::expand<128>(input.value(), symbols);
    auto const second =
        smd::cl::macroexpand::expand<128>(input.value(), symbols);
    if (!first.has_value() || !second.has_value()) {
        return false;
    }
    auto const fresh = [&](auto const &tree) {
        auto leaves = tree.leaves();
        auto const found = std::ranges::find_if(leaves, [&](auto const &atom) {
            auto const *s = std::get_if<smd::cl::reader::datum_symbol>(&atom);
            return s && !symbols.is_interned(s->id);
        });
        return found == leaves.end()
                   ? smd::cl::symbol::symbol_id{}
                   : std::get<smd::cl::reader::datum_symbol>(*found).id;
    };
    auto const a = fresh(first.value());
    auto const b = fresh(second.value());
    return a.valid() && b.valid() && a != b && a != *symbols.find("OR-TEMP") &&
           b != *symbols.find("OR-TEMP");
}
constexpr auto capacity_and_rewrite_failures_are_diagnosed() -> bool {
    table symbols;
    auto const input =
        smd::cl::reader::read<64, 16>("(or nil (when t 7))", symbols);
    auto const small = smd::cl::macroexpand::expand<5>(input.value(), symbols);
    auto const limited = smd::cl::macroexpand::expand<128>(
        input.value(), symbols, {.rewrites = 1});
    auto const enough = smd::cl::macroexpand::expand<128>(
        input.value(), symbols, {.rewrites = 2});
    auto const quoted =
        smd::cl::reader::read<64, 16>("'(or nil (when t 7))", symbols);
    auto const opaque = smd::cl::macroexpand::expand<128>(
        quoted.value(), symbols, {.rewrites = 0});
    return !small.has_value() &&
           std::string_view{small.error().message} ==
               "macro expansion output full" &&
           !limited.has_value() &&
           std::string_view{limited.error().message} ==
               "macro expansion rewrite limit exceeded" &&
           enough.has_value() && opaque.has_value();
}
constexpr auto list_and_symbol_storage_failures_are_diagnosed() -> bool {
    table symbols;
    auto const narrow = smd::cl::reader::read<32, 3>("(or nil 7)", symbols);
    auto const wide =
        smd::cl::macroexpand::expand<128>(narrow.value(), symbols);
    smd::cl::symbol::symbol_table<int, int, int, 64, 8> tiny;
    auto const input = smd::cl::reader::read<32, 8>("(or nil 7)", tiny);
    auto const names = smd::cl::macroexpand::expand<128>(input.value(), tiny);
    return !wide.has_value() &&
           std::string_view{wide.error().message} ==
               "macro expansion list too wide" &&
           !names.has_value() &&
           std::string_view{names.error().message} ==
               "macro expansion fresh symbol storage full";
}
} // namespace
static_assert(expanded_layout_matches_shape_order());
static_assert(fresh_ids_do_not_capture_or_repeat());
static_assert(capacity_and_rewrite_failures_are_diagnosed());
static_assert(list_and_symbol_storage_failures_are_diagnosed());
TEST_CASE("ExpandTest - ShapeAndLayoutHaveTheSameLeafOrder") {
    CHECK(expanded_layout_matches_shape_order());
}
TEST_CASE("ExpandTest - FreshIdentityAvoidsCapture") {
    CHECK(fresh_ids_do_not_capture_or_repeat());
}
TEST_CASE("ExpandTest - RewriteAndStorageLimits") {
    CHECK(capacity_and_rewrite_failures_are_diagnosed());
    CHECK(list_and_symbol_storage_failures_are_diagnosed());
}

namespace {
constexpr auto backquote_limits_and_data() -> bool {
    table symbols;
    auto const input =
        smd::cl::reader::read<64, 16>("`(1 ,x ,@xs . ,tail)", symbols);
    auto const zero = smd::cl::macroexpand::expand<256>(input.value(), symbols,
                                                        {.rewrites = 0});
    auto const small = smd::cl::macroexpand::expand<12>(input.value(), symbols);
    auto const good = smd::cl::macroexpand::expand<256>(input.value(), symbols);
    auto const vector = smd::cl::reader::read<64, 16>("`#(1 ,x)", symbols);
    auto const templated =
        smd::cl::macroexpand::expand<128>(vector.value(), symbols);
    auto const quoted = smd::cl::reader::read<64, 16>("'`(,x)", symbols);
    auto const data =
        smd::cl::macroexpand::expand<128>(quoted.value(), symbols);
    auto const combined =
        smd::cl::reader::read<64, 16>("`(,(or nil x))", symbols);
    auto const fuel = smd::cl::macroexpand::expand<256>(
        combined.value(), symbols, {.rewrites = 1});
    auto const narrow_input = smd::cl::reader::read<32, 1>("`(,x)", symbols);
    auto const narrow =
        smd::cl::macroexpand::expand<128>(narrow_input.value(), symbols);
    return !narrow.has_value() && !zero.has_value() && !small.has_value() &&
           good.has_value() && templated.has_value() && data.has_value() &&
           !fuel.has_value();
}
} // namespace
static_assert(backquote_limits_and_data());
TEST_CASE("ExpandTest - BackquoteLimitsAndQuotedTemplates") {
    CHECK(backquote_limits_and_data());
}

namespace {
using wide_tree = smd::cl::reader::datum_tree<128, 16>;

/// Expands @p source with M defined as a macro whose expander is @p reply.
template <class Reply>
constexpr auto expand_user(std::string_view source, int rewrites, Reply reply)
    -> smd::cl::foundation::result<wide_tree> {
    table symbols;
    symbols.set_macro(symbols.intern("M"), 0);
    auto const input = smd::cl::reader::read<64, 16>(source, symbols);
    if (!input.has_value()) {
        return input.error();
    }
    return smd::cl::macroexpand::expand_with<128>(
        input.value(), symbols,
        [&](wide_tree const &call) { return reply(call, symbols); },
        {.rewrites = rewrites});
}

// A macro whose expansion is its own call spends the whole budget.
constexpr auto user_macro_loops_hit_the_rewrite_limit() -> bool {
    auto const looped = expand_user(
        "(+ 1 (m))", 3,
        [](wide_tree const &call,
           table &) -> smd::cl::foundation::result<wide_tree> { return call; });
    return !looped.has_value() && std::string_view{looped.error().message} ==
                                      "macro expansion rewrite limit exceeded";
}

// Outermost first: the outer call receives its argument unexpanded, and a
// quoted call is never offered to the expander.
constexpr auto outer_calls_expand_before_their_arguments() -> bool {
    int calls = 0;
    auto const expanded = expand_user(
        "(list (m (m)) '(m))", 8,
        [&](wide_tree const &call,
            table &symbols) -> smd::cl::foundation::result<wide_tree> {
            ++calls;
            auto const &args = call.branch(call.root()).children;
            // (m (m)) becomes 7 without its argument ever being expanded.
            bool const nested = args.size() == 2;
            return smd::cl::reader::read<128, 16>(nested ? "7" : "8", symbols);
        });
    return expanded.has_value() && calls == 1;
}

constexpr auto defmacro_in_an_executable_position_is_diagnosed() -> bool {
    auto const nested = expand_user(
        "(let () (defmacro n () 1))", 8,
        [](wide_tree const &call,
           table &) -> smd::cl::foundation::result<wide_tree> { return call; });
    return !nested.has_value();
}
} // namespace
static_assert(user_macro_loops_hit_the_rewrite_limit());
static_assert(outer_calls_expand_before_their_arguments());
static_assert(defmacro_in_an_executable_position_is_diagnosed());
TEST_CASE("ExpandTest - UserMacroRewriteLimit") {
    CHECK(user_macro_loops_hit_the_rewrite_limit());
}
TEST_CASE("ExpandTest - UserMacrosExpandOutermostFirst") {
    CHECK(outer_calls_expand_before_their_arguments());
    CHECK(defmacro_in_an_executable_position_is_diagnosed());
}

namespace {
/// True if @p source expands to text that prints as @p expect, or fails
/// when @p expect is "error". Uninterned temporaries print by name.
constexpr auto expands_to(std::string_view source, std::string_view expect)
    -> bool {
    table symbols;
    auto const input = smd::cl::reader::read<64, 16>(source, symbols);
    if (!input.has_value()) {
        return false;
    }
    auto const output =
        smd::cl::macroexpand::expand<128>(input.value(), symbols);
    if (!output.has_value()) {
        return expect == "error";
    }
    auto const text = smd::cl::printer::prin1(output.value(), symbols);
    return output.value().is_children_before_parent() && text.has_value() &&
           std::string_view{text.value().begin(), text.value().end()} == expect;
}

/// Counts the user macro calls offered to the expander for @p source.
constexpr auto offered_calls(std::string_view source) -> int {
    int calls = 0;
    auto const expanded = expand_user(
        source, 8,
        [&](wide_tree const &,
            table &symbols) -> smd::cl::foundation::result<wide_tree> {
            ++calls;
            return smd::cl::reader::read<128, 16>("7", symbols);
        });
    return expanded.has_value() ? calls : -1;
}
} // namespace

static_assert(expands_to("(cond)", "NIL"));
static_assert(expands_to("(cond (a 1 2) (b))",
                         "(IF A (PROGN 1 2) (LET ((OR-TEMP B)) (IF OR-TEMP "
                         "OR-TEMP NIL)))"));
// A clause is not a form: (when) here is a test-only clause testing WHEN.
static_assert(expands_to("(cond (when))",
                         "(LET ((OR-TEMP WHEN)) (IF OR-TEMP OR-TEMP NIL))"));
static_assert(expands_to("(case k (1 a) ((2 3) b) (otherwise c))",
                         "(LET ((CASE-KEY K)) (IF (IF (EQL CASE-KEY (QUOTE 1)) "
                         "T NIL) (PROGN A) (IF (IF (EQL CASE-KEY (QUOTE 2)) T "
                         "(IF (EQL CASE-KEY (QUOTE 3)) T NIL)) (PROGN B) "
                         "(PROGN C))))"));
static_assert(expands_to("(case k (nil a) (() b))",
                         "(LET ((CASE-KEY K)) NIL)"));
static_assert(expands_to("(return)", "(RETURN-FROM NIL)"));
static_assert(expands_to("(return (when a b))",
                         "(RETURN-FROM NIL (IF A (PROGN B) NIL))"));
static_assert(expands_to("(cond 1)", "error"));
static_assert(expands_to("(case k (t 1) (2 3))", "error"));
static_assert(expands_to("(case)", "error"));
static_assert(expands_to("(return 1 2)", "error"));
static_assert(offered_calls("(cond (m))") == 0);
static_assert(offered_calls("(cond ((m) (m)))") == 2);
static_assert(offered_calls("(case (m) ((m) (m)))") == 2);
TEST_CASE("ExpandTest - CondCaseAndReturn") {
    CHECK(expands_to("(cond (a 1 2) (b))",
                     "(IF A (PROGN 1 2) (LET ((OR-TEMP B)) (IF OR-TEMP "
                     "OR-TEMP NIL)))"));
    CHECK(expands_to("(case k (nil a) (() b))", "(LET ((CASE-KEY K)) NIL)"));
    CHECK(expands_to("(case k (t 1) (2 3))", "error"));
}
TEST_CASE("ExpandTest - ClausesAreNotForms") {
    CHECK(offered_calls("(cond (m))") == 0);
    CHECK(offered_calls("(case (m) ((m) (m)))") == 2);
}

// TAGBODY's tags are the atoms it was written with, so a statement that
// expands to an atom is kept compound; a tag and a GO operand are not forms.
static_assert(expands_to("(tagbody (and) a (or x))",
                         "(TAGBODY (PROGN T) A (PROGN X))"));
static_assert(expands_to("(tagbody (go (and)) (when a b))",
                         "(TAGBODY (GO (AND)) (IF A (PROGN B) NIL))"));
static_assert(expands_to("(tagbody (progn (and)))", "(TAGBODY (PROGN T))"));
static_assert(expands_to("(tagbody a (f 1) 2)", "(TAGBODY A (F 1) 2)"));
static_assert(offered_calls("(tagbody m (m) (go (m)) (f (m)))") == 2);

namespace {
constexpr auto a_user_macro_statement_stays_a_statement() -> bool {
    auto const expanded = expand_user(
        "(tagbody (m) 7)", 8,
        [](wide_tree const &,
           table &symbols) -> smd::cl::foundation::result<wide_tree> {
            return smd::cl::reader::read<128, 16>("7", symbols);
        });
    if (!expanded.has_value()) {
        return false;
    }
    auto const &tree = expanded.value();
    auto const &body = tree.branch(tree.root()).children;
    return tree.is_children_before_parent() && body.size() == 3 &&
           !tree.is_leaf(body[1]) && tree.is_leaf(body[2]);
}
} // namespace
static_assert(a_user_macro_statement_stays_a_statement());

TEST_CASE("ExpandTest - TagbodyStatements") {
    CHECK(expands_to("(tagbody (and) a (or x))",
                     "(TAGBODY (PROGN T) A (PROGN X))"));
    CHECK(offered_calls("(tagbody m (m) (go (m)) (f (m)))") == 2);
    CHECK(a_user_macro_statement_stays_a_statement());
}

// The multiple-value macros expand to MULTIPLE-VALUE-CALL. A binding list is
// names, never a form, and missing or extra values go to &OPTIONAL and a
// fresh &REST variable.
static_assert(expands_to(
    "(multiple-value-bind (a b) (f) (declare (special a)) (g a b))",
    "(MULTIPLE-VALUE-CALL (LAMBDA (&OPTIONAL A B &REST REST) (DECLARE "
    "(SPECIAL A)) (G A B)) (F))"));
static_assert(expands_to("(multiple-value-bind () (f))",
                         "(MULTIPLE-VALUE-CALL (LAMBDA (&OPTIONAL &REST REST)) "
                         "(F))"));
static_assert(expands_to("(multiple-value-bind (when) (and) (or))",
                         "(MULTIPLE-VALUE-CALL (LAMBDA (&OPTIONAL WHEN &REST "
                         "REST) NIL) T)"));
static_assert(expands_to("(multiple-value-list (f))",
                         "(MULTIPLE-VALUE-CALL (FUNCTION LIST) (F))"));
static_assert(expands_to("(multiple-value-prog1 (f) (g))",
                         "(MULTIPLE-VALUE-CALL (FUNCTION VALUES) (F) (PROGN "
                         "(G) (VALUES)))"));
static_assert(expands_to("(multiple-value-bind a (f))", "error"));
static_assert(expands_to("(multiple-value-bind (a))", "error"));
static_assert(expands_to("(multiple-value-list)", "error"));
static_assert(expands_to("(multiple-value-list 1 2)", "error"));
static_assert(expands_to("(multiple-value-prog1)", "error"));
static_assert(offered_calls("(multiple-value-bind (m) (m) (m))") == 2);

// HANDLER-BIND evaluates its handler forms into a cluster and runs its body
// as a thunk with the cluster established. A binding is (type handler).
static_assert(expands_to("(handler-bind ((error #'f) (warning g)) (declare "
                         "(special x)) (h))",
                         "(%HANDLER-BIND (LIST (QUOTE ERROR) (FUNCTION F) "
                         "(QUOTE WARNING) G) (LAMBDA NIL (DECLARE (SPECIAL X)) "
                         "(H)))"));
static_assert(expands_to("(handler-bind () 1)",
                         "(%HANDLER-BIND (LIST) (LAMBDA NIL 1))"));
static_assert(expands_to("(handler-bind ((error)) 1)", "error"));
static_assert(expands_to("(handler-bind (error) 1)", "error"));
static_assert(offered_calls("(handler-bind ((m (m))) (m))") == 2);

// HANDLER-CASE transfers to a clause's tag before running the clause, and a
// :NO-ERROR clause receives every value of a form that returns.
static_assert(expands_to(
    "(handler-case (f) (error (c) (g c)) (warning () 2))",
    "(BLOCK HANDLER-CASE (LET ((CONDITION NIL)) (TAGBODY (RETURN-FROM "
    "HANDLER-CASE (%HANDLER-BIND (LIST (QUOTE ERROR) (LAMBDA (SIGNALED) (SETQ "
    "CONDITION SIGNALED) (GO CLAUSE)) (QUOTE WARNING) (LAMBDA (SIGNALED) "
    "(SETQ CONDITION SIGNALED) (GO CLAUSE))) (LAMBDA NIL (F)))) CLAUSE "
    "(RETURN-FROM HANDLER-CASE (LET ((C CONDITION)) (G C))) CLAUSE "
    "(RETURN-FROM HANDLER-CASE (LET NIL 2)))))"));
static_assert(expands_to(
    "(handler-case (f) (:no-error (a b) (+ a b)))",
    "(BLOCK HANDLER-CASE (MULTIPLE-VALUE-CALL (LAMBDA (A B) (+ A B)) (BLOCK "
    "NO-ERROR (RETURN-FROM HANDLER-CASE (BLOCK HANDLER-CASE (LET ((CONDITION "
    "NIL)) (TAGBODY (RETURN-FROM HANDLER-CASE (%HANDLER-BIND (LIST) (LAMBDA "
    "NIL (RETURN-FROM NO-ERROR (F))))))))))))"));
static_assert(expands_to("(handler-case)", "error"));
static_assert(expands_to("(handler-case 1 (error (a b) 2))", "error"));
static_assert(expands_to("(handler-case 1 (:no-error () 1) (error () 2))",
                         "error"));
static_assert(expands_to("(handler-case 1 ((or error) () 2))", "error"));
static_assert(offered_calls("(handler-case (m) (m (m) (m)))") == 2);

// IGNORE-ERRORS is HANDLER-CASE with one ERROR clause returning two values.
static_assert(expands_to(
    "(ignore-errors (f) (g))",
    "(BLOCK HANDLER-CASE (LET ((CONDITION NIL)) (TAGBODY (RETURN-FROM "
    "HANDLER-CASE (%HANDLER-BIND (LIST (QUOTE ERROR) (LAMBDA (SIGNALED) (SETQ "
    "CONDITION SIGNALED) (GO CLAUSE))) (LAMBDA NIL (PROGN (F) (G))))) CLAUSE "
    "(RETURN-FROM HANDLER-CASE (LET ((CONDITION CONDITION)) (VALUES NIL "
    "CONDITION))))))"));

// WITH-OUTPUT-TO-STRING binds its variable to a fresh stream, takes the
// text after the forms, and closes the stream however they exit.
static_assert(expands_to(
    "(with-output-to-string (s) (f s))",
    "(LET ((S (MAKE-STRING-OUTPUT-STREAM))) (UNWIND-PROTECT (PROGN (F S) "
    "(GET-OUTPUT-STREAM-STRING S)) (CLOSE S)))"));
static_assert(expands_to("(with-output-to-string (s))",
                         "(LET ((S (MAKE-STRING-OUTPUT-STREAM))) "
                         "(UNWIND-PROTECT (PROGN (GET-OUTPUT-STREAM-STRING S)) "
                         "(CLOSE S)))"));
static_assert(expands_to("(with-output-to-string s)", "error"));
static_assert(expands_to("(with-output-to-string ())", "error"));
static_assert(expands_to("(with-output-to-string (1))", "error"));
static_assert(expands_to("(with-output-to-string (s x))", "error"));

// DOTIMES, DOLIST, DO, DO* and the simple LOOP are a NIL block around a
// TAGBODY with uninterned tags; the body's own atoms are its tags, and its
// declarations move to the head of the LET that binds the variables.
static_assert(expands_to(
    "(dotimes (i n) (f i))",
    "(BLOCK NIL (LET ((COUNT N) (I 0)) (TAGBODY TOP (IF (>= I COUNT) (GO "
    "END)) (F I) (SETQ I (1+ I)) (GO TOP) END) NIL))"));
static_assert(expands_to(
    "(dotimes (i n r) (declare (special i)) a (f))",
    "(BLOCK NIL (LET ((COUNT N) (I 0)) (DECLARE (SPECIAL I)) (TAGBODY TOP "
    "(IF (>= I COUNT) (GO END)) A (F) (SETQ I (1+ I)) (GO TOP) END) R))"));
static_assert(expands_to(
    "(dolist (x l r) (f x))",
    "(BLOCK NIL (LET ((TAIL L)) (TAGBODY TOP (IF (NULL TAIL) (GO END)) (LET "
    "((X (CAR TAIL))) (TAGBODY (F X))) (SETQ TAIL (CDR TAIL)) (GO TOP) END) "
    "(LET ((X NIL)) R)))"));
static_assert(expands_to(
    "(do ((i 0 (1+ i)) (j 1 (f j)) k) ((g i) r) (h))",
    "(BLOCK NIL (LET ((I 0) (J 1) (K NIL)) (TAGBODY TOP (IF (G I) (GO END)) "
    "(H) (LET ((STEP (1+ I)) (STEP (F J))) (SETQ I STEP) (SETQ J STEP)) (GO "
    "TOP) END) R))"));
static_assert(expands_to(
    "(do* ((i 0 (1+ i)) (j i i)) ((g)))",
    "(BLOCK NIL (LET* ((I 0) (J I)) (TAGBODY TOP (IF (G) (GO END)) (SETQ I "
    "(1+ I)) (SETQ J I) (GO TOP) END) NIL))"));
static_assert(expands_to("(do () (t))", "(BLOCK NIL (LET NIL (TAGBODY TOP (IF "
                                        "T (GO END)) (GO TOP) END) NIL))"));
static_assert(expands_to("(loop (f) (g))",
                         "(BLOCK NIL (TAGBODY TOP (F) (G) (GO TOP)))"));
static_assert(expands_to("(dotimes)", "error"));
static_assert(expands_to("(dotimes (i))", "error"));
static_assert(expands_to("(dotimes (i 1 2 3))", "error"));
static_assert(expands_to("(dolist (3 l))", "error"));
static_assert(expands_to("(do ((i 0 1 2)) (t))", "error"));
static_assert(expands_to("(do ((i 0)) ())", "error"));
static_assert(expands_to("(do* 5 (t))", "error"));
static_assert(expands_to("(loop a)", "error"));
// A spec's forms, the end clause and the body are expanded; the variable
// names are not.
static_assert(offered_calls("(dotimes (m (m) (m)) (m))") == 3);
static_assert(offered_calls("(dolist (m (m) (m)) (m))") == 3);
static_assert(offered_calls("(do ((m (m) (m)) m) ((m) (m)) (m))") == 5);
static_assert(offered_calls("(loop (m) (m))") == 2);

// FLET and LABELS become LET over uninterned variables; a call to a local
// function is a FUNCALL of its variable, and #'f is the variable.
static_assert(expands_to("(flet ((f (x) (g x))) (f 1))",
                         "(LET ((F (LAMBDA (X) (BLOCK F (G X))))) (FUNCALL F "
                         "1))"));
static_assert(expands_to("(labels ((f (x) (f x))) (f 1))",
                         "(LET ((F NIL)) (SETQ F (LAMBDA (X) (BLOCK F "
                         "(FUNCALL F X)))) (FUNCALL F 1))"));
static_assert(expands_to("(flet ((f () 1)) #'f (function f) 'f)",
                         "(LET ((F (LAMBDA NIL (BLOCK F 1)))) F F (QUOTE F))"));
static_assert(expands_to("(labels ((f () 1)) (declare (special x)) (f))",
                         "(LET ((F NIL)) (DECLARE (SPECIAL X)) (SETQ F "
                         "(LAMBDA NIL (BLOCK F 1))) (FUNCALL F))"));
static_assert(expands_to("(flet ((f (x) (declare (special x)) x)) (f 1))",
                         "(LET ((F (LAMBDA (X) (DECLARE (SPECIAL X)) (BLOCK F "
                         "X)))) (FUNCALL F 1))"));
static_assert(expands_to("(flet ((f () (g))) (g))",
                         "(LET ((F (LAMBDA NIL (BLOCK F (G))))) (G))"));
static_assert(expands_to("(flet)", "error"));
static_assert(expands_to("(flet f (f))", "error"));
static_assert(expands_to("(flet ((f)) 1)", "error"));
static_assert(expands_to("(labels ((3 () 1)) 1)", "error"));
static_assert(offered_calls("(flet ((f (x) (m))) (m))") == 2);
static_assert(offered_calls("(labels ((f (&optional (x (m))) (m))) (m))") == 3);

TEST_CASE("ExpandTest - StreamMacros") {
    CHECK(expands_to("(with-output-to-string (s) 1)",
                     "(LET ((S (MAKE-STRING-OUTPUT-STREAM))) (UNWIND-PROTECT "
                     "(PROGN 1 (GET-OUTPUT-STREAM-STRING S)) (CLOSE S)))"));
    CHECK(expands_to("(with-output-to-string (s x))", "error"));
    CHECK(offered_calls("(with-output-to-string (s) (m) (m))") == 2);
}

TEST_CASE("ExpandTest - IterationMacros") {
    CHECK(expands_to("(loop (f))", "(BLOCK NIL (TAGBODY TOP (F) (GO TOP)))"));
    CHECK(expands_to("(do ((i 0 (h))) ((g)))",
                     "(BLOCK NIL (LET ((I 0)) (TAGBODY TOP (IF (G) (GO END)) "
                     "(SETQ I (H)) (GO TOP) END) NIL))"));
    CHECK(expands_to("(dolist (x))", "error"));
    CHECK(offered_calls("(do ((m (m) (m)) m) ((m) (m)) (m))") == 5);
}

TEST_CASE("ExpandTest - LocalFunctions") {
    CHECK(expands_to("(flet ((f () 1)) (flet ((f () (f))) (f)))",
                     "(LET ((F (LAMBDA NIL (BLOCK F 1)))) (LET ((F (LAMBDA "
                     "NIL (BLOCK F (FUNCALL F))))) (FUNCALL F)))"));
    CHECK(expands_to("(labels ((f)) 1)", "error"));
    CHECK(offered_calls("(flet ((f (x) (m))) (m))") == 2);
}

TEST_CASE("ExpandTest - ConditionMacros") {
    CHECK(expands_to("(handler-bind () 1)",
                     "(%HANDLER-BIND (LIST) (LAMBDA NIL 1))"));
    CHECK(expands_to("(handler-case 1 (error (a b) 2))", "error"));
    CHECK(offered_calls("(handler-case (m) (m (m) (m)))") == 2);
    CHECK(offered_calls("(handler-bind ((m (m))) (m))") == 2);
}

TEST_CASE("ExpandTest - RestartMacros") {
    CHECK(expands_to("(restart-bind () 1)",
                     "(%RESTART-BIND (LIST) (LAMBDA NIL 1))"));
    CHECK(expands_to("(restart-case 1 (r))", "error"));
    CHECK(expands_to("(restart-case 1 (r () :test f 2))", "error"));
    CHECK(expands_to("(with-simple-restart r 1)", "error"));
    CHECK(offered_calls("(restart-case (m) (m (m) (m)))") == 2);
    CHECK(offered_calls("(restart-bind ((m (m))) (m))") == 2);
    CHECK(offered_calls("(with-simple-restart (m (m)) (m))") == 1);
}

TEST_CASE("ExpandTest - MultipleValueMacros") {
    CHECK(expands_to("(multiple-value-list (f))",
                     "(MULTIPLE-VALUE-CALL (FUNCTION LIST) (F))"));
    CHECK(expands_to("(multiple-value-bind a (f))", "error"));
    CHECK(offered_calls("(multiple-value-bind (m) (m) (m))") == 2);
}

// SETF stores each object in its place in turn. A variable stores by SETQ,
// a place on a list through RPLACA or RPLACD, read back with CAR or CDR,
// and ELT, SVREF, AREF, CHAR and SCHAR through a store builtin. No
// temporary is bound: each form calls functions only, so its arguments
// are evaluated once, left to right.
static_assert(expands_to("(setf)", "NIL"));
static_assert(expands_to("(setf x 1)", "(SETQ X 1)"));
static_assert(expands_to("(setf x 1 y 2)", "(PROGN (SETQ X 1) (SETQ Y 2))"));
static_assert(expands_to("(setf (car p) v)", "(CAR (RPLACA P V))"));
static_assert(expands_to("(setf (rest p) v)", "(CDR (RPLACD P V))"));
static_assert(expands_to("(setf (first p) v)", "(CAR (RPLACA P V))"));
static_assert(expands_to("(setf (third p) v)",
                         "(CAR (RPLACA (NTHCDR 2 P) V))"));
static_assert(expands_to("(setf (nth n p) v)",
                         "(CAR (RPLACA (NTHCDR N P) V))"));
static_assert(expands_to("(setf (elt s i) v)", "(%SET-ELT S I V)"));
static_assert(expands_to("(setf (svref s i) v)", "(%SET-SVREF S I V)"));
static_assert(expands_to("(setf (aref s i) v)", "(%SET-AREF S I V)"));
static_assert(expands_to("(setf (schar s i) v)", "(%SET-CHAR S I V)"));
static_assert(expands_to("(setf (car (when a b)) (or c))",
                         "(CAR (RPLACA (IF A (PROGN B) NIL) C))"));
static_assert(expands_to("(quote (setf x 1))", "(QUOTE (SETF X 1))"));
static_assert(expands_to("(setf x)", "error"));
static_assert(expands_to("(setf (car) 1)", "error"));
static_assert(expands_to("(setf (aref v 0 0) 1)", "error"));
static_assert(expands_to("(setf (foo x) 1)", "error"));
static_assert(expands_to("(setf 5 1)", "error"));

static_assert(expands_to("(incf x)", "(SETQ X (+ X 1))"));
static_assert(expands_to("(decf x d)", "(SETQ X (- X D))"));
static_assert(expands_to("(incf (car p))",
                         "(LET* ((PLACE P)) (CAR (RPLACA PLACE (+ (CAR "
                         "PLACE) 1))))"));
static_assert(expands_to("(incf (svref v i) d)",
                         "(LET* ((PLACE V) (PLACE I)) (%SET-SVREF PLACE "
                         "PLACE (+ (SVREF PLACE PLACE) D)))"));
static_assert(expands_to("(push a x)", "(SETQ X (CONS A X))"));
static_assert(expands_to("(push a (cdr p))",
                         "(LET* ((ITEM A) (PLACE P)) (CDR (RPLACD PLACE "
                         "(CONS ITEM (CDR PLACE)))))"));
static_assert(expands_to("(pushnew a x)", "(SETQ X (ADJOIN A X))"));
static_assert(expands_to("(pushnew a x :test f :key g)",
                         "(SETQ X (ADJOIN A X :TEST F :KEY G))"));
static_assert(expands_to("(pushnew a (car p) :test f)",
                         "(LET* ((ITEM A) (PLACE P)) (CAR (RPLACA PLACE "
                         "(ADJOIN ITEM (CAR PLACE) :TEST F))))"));
static_assert(expands_to("(pushnew a)", "error"));
static_assert(expands_to("(pushnew a x :test)", "error"));
static_assert(expands_to("(pushnew a (foo x))", "error"));
static_assert(expands_to("(pop x)",
                         "(LET* ((LIST X)) (SETQ X (CDR LIST)) (CAR LIST))"));
static_assert(expands_to("(psetf)", "NIL"));
static_assert(expands_to("(psetf a b b a)",
                         "(LET* ((NEW B)) (LET* ((NEW A)) (PROGN (SETQ A "
                         "NEW) (SETQ B NEW)) NIL))"));
static_assert(expands_to("(rotatef)", "NIL"));
static_assert(expands_to("(rotatef a b)",
                         "(LET* ((OLD A)) (LET* ((OLD B)) (PROGN (SETQ A "
                         "OLD) (SETQ B OLD)) NIL))"));
static_assert(expands_to("(shiftf a b)",
                         "(LET* ((OLD A) (NEW B)) (SETQ A NEW) OLD)"));
static_assert(expands_to("(quote (incf x))", "(QUOTE (INCF X))"));
static_assert(expands_to("(incf)", "error"));
static_assert(expands_to("(incf x 1 2)", "error"));
static_assert(expands_to("(push a)", "error"));
static_assert(expands_to("(pop)", "error"));
static_assert(expands_to("(psetf a)", "error"));
static_assert(expands_to("(shiftf a)", "error"));
static_assert(expands_to("(rotatef (foo a))", "error"));
static_assert(expands_to("(incf 5)", "error"));

/// Each temporary of one expansion is a distinct uninterned symbol, even
/// where the program uses a variable of the same name.
constexpr auto temporaries_are_fresh() -> bool {
    table symbols;
    auto const input =
        smd::cl::reader::read<64, 16>("(incf (svref place i))", symbols);
    if (!input.has_value()) {
        return false;
    }
    auto const output =
        smd::cl::macroexpand::expand<128>(input.value(), symbols);
    if (!output.has_value()) {
        return false;
    }
    auto const &tree = output.value();
    auto const &bindings =
        tree.branch(tree.branch(tree.root()).children[1]).children;
    auto const name = [&](int binding) {
        return std::get<smd::cl::reader::datum_symbol>(
                   tree.leaf(tree.branch(binding).children[0]))
            .id;
    };
    auto const first = name(bindings[0]);
    auto const second = name(bindings[1]);
    return first != second && !symbols.is_interned(first) &&
           !symbols.is_interned(second);
}
static_assert(temporaries_are_fresh());

TEST_CASE("ExpandTest - PlaceMacros") {
    CHECK(expands_to("(incf (car p))",
                     "(LET* ((PLACE P)) (CAR (RPLACA PLACE (+ (CAR PLACE) "
                     "1))))"));
    CHECK(expands_to("(shiftf a b)",
                     "(LET* ((OLD A) (NEW B)) (SETQ A NEW) OLD)"));
    CHECK(expands_to("(psetf a)", "error"));
    CHECK(temporaries_are_fresh());
}

TEST_CASE("ExpandTest - Setf") {
    CHECK(expands_to("(setf x 1 y 2)", "(PROGN (SETQ X 1) (SETQ Y 2))"));
    CHECK(expands_to("(setf (nth n p) v)", "(CAR (RPLACA (NTHCDR N P) V))"));
    CHECK(expands_to("(setf (char s i) v)", "(%SET-CHAR S I V)"));
    CHECK(expands_to("(setf (foo x) 1)", "error"));
}
