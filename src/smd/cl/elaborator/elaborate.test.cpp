// src/smd/cl/elaborator/elaborate.test.cpp                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/elaborator/elaborate.hpp>
#include <smd/cl/elaborator/elaborate.hpp> // test 2nd include OK

#include <smd/cl/core/ast.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/result_instances.hpp>
#include <smd/cl/reader/read.hpp>
#include <smd/cl/symbol/symbol_table.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <ranges>
#include <string_view>
#include <variant>

using smd::cl::core::core_block;
using smd::cl::core::core_call;
using smd::cl::core::core_character;
using smd::cl::core::core_cons;
using smd::cl::core::core_defun;
using smd::cl::core::core_fixnum;
using smd::cl::core::core_if;
using smd::cl::core::core_keyword;
using smd::cl::core::core_lambda;
using smd::cl::core::core_leaf;
using smd::cl::core::core_nil;
using smd::cl::core::core_progn;
using smd::cl::core::core_quoted_symbol;
using smd::cl::core::core_rational;
using smd::cl::core::core_return_from;
using smd::cl::core::core_string;
using smd::cl::core::core_t;
using smd::cl::core::core_tag;
using smd::cl::core::core_tree;
using smd::cl::core::core_unwind_protect;
using smd::cl::core::core_variable;
using smd::cl::core::core_vector;
using smd::cl::elaborator::elaborate;
using smd::cl::elaborator::elaborate_into;
using smd::cl::foundation::and_then;
using smd::cl::foundation::result;
using smd::cl::reader::datum_tree;
using smd::cl::reader::read;
using smd::cl::symbol::symbol_id;

namespace {

// Slot types are the evaluator's business (R5); ints stand in.
using sym_table = smd::cl::symbol::symbol_table<int, int, int, 64, 512>;

constexpr int datum_nodes = 64;
constexpr int datum_list = 8;
constexpr int core_nodes = 64;
constexpr int core_children = 8;

using tree = core_tree<core_nodes, core_children>;

constexpr auto elaborate_text(std::string_view text, sym_table &symbols)
    -> result<tree> {
    return and_then(
        read<datum_nodes, datum_list>(text, symbols),
        [&symbols](datum_tree<datum_nodes, datum_list> const &form) {
            return elaborate<core_nodes, core_children>(form, symbols);
        });
}

// Elaborates with a throwaway table, for the cases that do not need to ask
// the table anything afterwards.
constexpr auto elaborated(std::string_view text) -> result<tree> {
    sym_table symbols;
    return elaborate_text(text, symbols);
}

constexpr auto fails(std::string_view text) -> bool {
    return !elaborated(text).has_value();
}

// True when text elaborates to a single leaf equal to expected.
constexpr auto is_leaf(std::string_view text, core_leaf const &expected)
    -> bool {
    auto const r = elaborated(text);
    return r.has_value() && r.value().size() == 1 && r.value().root() == 0 &&
           r.value().leaf(0) == expected;
}

// ------------------------------------------------------------------
// The merge criterion: (if (zerop n) 1 nil) is the shape core/ast.test.cpp
// builds by hand, with the ids the reader actually interned.
// ------------------------------------------------------------------

constexpr auto expected_conditional(symbol_id zerop, symbol_id n) -> tree {
    tree t;
    int const variable = t.add_leaf(core_leaf{core_variable{n}});
    tree::child_list arguments;
    arguments.push_back(variable);
    int const test = t.add_branch(core_tag{core_call{zerop}}, arguments);
    int const then_arm = t.add_leaf(core_leaf{core_fixnum{1}});
    int const else_arm = t.add_leaf(core_leaf{core_nil{}});
    tree::child_list arms;
    arms.push_back(test);
    arms.push_back(then_arm);
    arms.push_back(else_arm);
    t.set_root(t.add_branch(core_tag{core_if{}}, arms));
    return t;
}

constexpr auto elaborates_the_sample_core() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("(if (zerop n) 1 nil)", symbols);
    auto const zerop = symbols.find("ZEROP");
    auto const n = symbols.find("N");
    return r.has_value() && zerop && n &&
           r.value() == expected_conditional(*zerop, *n);
}

// ------------------------------------------------------------------
// Atoms
// ------------------------------------------------------------------

constexpr auto self_evaluating_atoms() -> bool {
    return is_leaf("42", core_leaf{core_fixnum{42}}) &&
           is_leaf("-7", core_leaf{core_fixnum{-7}}) &&
           is_leaf("nil", core_leaf{core_nil{}}) &&
           is_leaf("()", core_leaf{core_nil{}}) &&
           is_leaf("t", core_leaf{core_t{}}) &&
           is_leaf("#\\a", core_leaf{core_character{'a'}}) &&
           is_leaf("#\\Space", core_leaf{core_character{' '}});
}

constexpr auto keywords_and_variables_carry_their_ids() -> bool {
    sym_table symbols;
    auto const keyword = elaborate_text(":foo", symbols);
    auto const variable = elaborate_text("foo", symbols);
    auto const keyword_id = symbols.find(":FOO");
    auto const variable_id = symbols.find("FOO");
    // Decision D7 carries over: a keyword and a like-named symbol are
    // distinct table entries, so these ids differ.
    return keyword.has_value() && variable.has_value() && keyword_id &&
           variable_id && *keyword_id != *variable_id &&
           keyword.value().leaf(0) == core_leaf{core_keyword{*keyword_id}} &&
           variable.value().leaf(0) == core_leaf{core_variable{*variable_id}};
}

constexpr auto string_literals_carry_their_own_characters() -> bool {
    auto const r = elaborated("\"hi\"");
    if (!r.has_value() || r.value().size() != 1) {
        return false;
    }
    auto const *literal = std::get_if<core_string>(&r.value().leaf(0));
    return literal != nullptr && literal->view() == "hi";
}

// Decision D19: readable is not executable. The reader accepts the whole
// tower's syntax; the elaborator says so when the semantics are missing,
// which they are for floats.
constexpr auto tower_literals_are_readable_but_not_executable() -> bool {
    return fails("1.5") && fails("(+ 1 1.5)") && fails("'1.5");
}

// A bignum or ratio literal carries its spelling and its radix to the
// machine, which reads the digits.
constexpr auto rational_literals_carry_their_spelling() -> bool {
    sym_table symbols;
    auto const hex = elaborate_text("#xFFFFFFFFFFFF", symbols);
    auto const decimal = elaborate_text("-4294967296", symbols);
    auto const ratio = elaborate_text("#x10/3", symbols);
    if (!hex.has_value() || !decimal.has_value() || !ratio.has_value()) {
        return false;
    }
    auto const *wide = std::get_if<core_rational>(&hex.value().leaf(0));
    auto const *negative = std::get_if<core_rational>(&decimal.value().leaf(0));
    auto const *third = std::get_if<core_rational>(&ratio.value().leaf(0));
    return wide != nullptr && wide->view() == "FFFFFFFFFFFF" &&
           wide->radix == 16 && negative != nullptr &&
           negative->view() == "-4294967296" && negative->radix == 10 &&
           third != nullptr && third->view() == "10/3" && third->radix == 16;
}

constexpr auto deferred_syntax_is_diagnosed() -> bool {
    return fails("`x") && fails(",x");
}

// ------------------------------------------------------------------
// Compound forms
// ------------------------------------------------------------------

constexpr auto calls_put_the_callee_in_the_tag() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("(car x)", symbols);
    auto const car = symbols.find("CAR");
    if (!r.has_value() || !car) {
        return false;
    }
    auto const &t = r.value();
    auto const &root = t.branch(t.root());
    // Lisp-2: the callee is not a child, so the call has exactly one child.
    return t.size() == 2 && std::holds_alternative<core_call>(root.tag) &&
           std::get<core_call>(root.tag).callee == *car &&
           root.children.size() == 1;
}

constexpr auto calls_may_take_no_arguments() -> bool {
    auto const r = elaborated("(f)");
    return r.has_value() && r.value().size() == 1 &&
           r.value().branch(r.value().root()).children.empty();
}

constexpr auto conditionals_take_two_or_three_arms() -> bool {
    auto const two = elaborated("(if a b)");
    auto const three = elaborated("(if a b c)");
    return two.has_value() &&
           two.value().branch(two.value().root()).children.size() == 2 &&
           three.has_value() &&
           three.value().branch(three.value().root()).children.size() == 3 &&
           fails("(if)") && fails("(if a)") && fails("(if a b c d)");
}

constexpr auto sequences_lower_to_progn() -> bool {
    auto const body = elaborated("(progn 1 2)");
    return body.has_value() &&
           std::holds_alternative<core_progn>(
               body.value().branch(body.value().root()).tag) &&
           body.value().branch(body.value().root()).children.size() == 2 &&
           // (progn) is NIL, which needs no progn node at all.
           is_leaf("(progn)", core_leaf{core_nil{}});
}

constexpr auto a_form_head_must_name_a_function() -> bool {
    return fails("(1 2)") && fails("(nil)") && fails("(t)") &&
           fails("((f) 1)") && fails("(\"s\")");
}

// ------------------------------------------------------------------
// Quotation
// ------------------------------------------------------------------

// 'x and (quote x) are the same form (ANSI 2.4.6), so they must elaborate
// to the same core, and neither needs a node of its own.
constexpr auto both_spellings_of_quote_agree() -> bool {
    // One table for both: identity is id comparison (decision D12), so two
    // cores are only comparable when their symbols came from one table.
    sym_table symbols;
    auto const a = elaborate_text("'x", symbols);
    auto const b = elaborate_text("(quote x)", symbols);
    return a.has_value() && b.has_value() && a.value() == b.value() &&
           a.value().size() == 1 &&
           std::holds_alternative<core_quoted_symbol>(a.value().leaf(0));
}

// A quoted symbol is data; an unquoted one is a variable reference. Same
// atom, same id, different leaf — the position picks the namespace.
constexpr auto quoting_changes_the_namespace_not_the_symbol() -> bool {
    sym_table symbols;
    auto const quoted = elaborate_text("'foo", symbols);
    auto const bare = elaborate_text("foo", symbols);
    auto const id = symbols.find("FOO");
    return quoted.has_value() && bare.has_value() && id &&
           quoted.value().leaf(0) == core_leaf{core_quoted_symbol{*id}} &&
           bare.value().leaf(0) == core_leaf{core_variable{*id}};
}

// Constants are already themselves, so quoting them adds nothing.
constexpr auto quoted_constants_are_the_constants() -> bool {
    return is_leaf("'42", core_leaf{core_fixnum{42}}) &&
           is_leaf("'nil", core_leaf{core_nil{}}) &&
           is_leaf("'()", core_leaf{core_nil{}}) &&
           is_leaf("'t", core_leaf{core_t{}}) &&
           is_leaf("'#\\a", core_leaf{core_character{'a'}});
}

constexpr auto quoted_lists_are_hermetic_pairs() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("'(a b)", symbols);
    auto const a = symbols.find("A");
    auto const b = symbols.find("B");
    if (!r.has_value() || !a || !b) {
        return false;
    }
    auto const &t = r.value();
    auto const &outer = t.branch(t.root());
    if (!std::holds_alternative<core_cons>(outer.tag) ||
        outer.children.size() != 2) {
        return false;
    }
    auto const &inner = t.branch(outer.children[1]);
    return t.leaf(outer.children[0]) == core_leaf{core_quoted_symbol{*a}} &&
           std::holds_alternative<core_cons>(inner.tag) &&
           t.leaf(inner.children[0]) == core_leaf{core_quoted_symbol{*b}} &&
           t.leaf(inner.children[1]) == core_leaf{core_nil{}};
}

// A vector literal is a hermetic vector of data, quoted or not: its
// symbols are quoted, not variables.
constexpr auto vector_literals_are_hermetic_vectors() -> bool {
    sym_table symbols;
    auto const bare = elaborate_text("#(a 1)", symbols);
    auto const quoted = elaborate_text("'#(a 1)", symbols);
    auto const a = symbols.find("A");
    if (!bare.has_value() || !quoted.has_value() || !a) {
        return false;
    }
    auto const is_vector_of_a_and_1 = [&a](auto const &t) {
        auto const &root = t.branch(t.root());
        return std::holds_alternative<core_vector>(root.tag) &&
               root.children.size() == 2 &&
               t.leaf(root.children[0]) == core_leaf{core_quoted_symbol{*a}} &&
               t.leaf(root.children[1]) == core_leaf{core_fixnum{1}};
    };
    return is_vector_of_a_and_1(bare.value()) &&
           is_vector_of_a_and_1(quoted.value()) &&
           !symbols.find("VECTOR").has_value();
}

// The pairs a quoted list builds are literal data, not a call to whatever
// the function slot of CONS happens to hold.
constexpr auto quoted_lists_do_not_call_cons() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("'(a)", symbols);
    return r.has_value() && !symbols.find("CONS").has_value();
}

// ''x is the two-element list (QUOTE X): ANSI 2.4.6 fixes that
// representation, and the reader never spelled QUOTE, so the elaborator
// interns it.
constexpr auto nested_quotation_materializes_the_operator() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("''x", symbols);
    auto const quote = symbols.find("QUOTE");
    auto const x = symbols.find("X");
    if (!r.has_value() || !quote || !x) {
        return false;
    }
    auto const &t = r.value();
    auto const &outer = t.branch(t.root());
    auto const &inner = t.branch(outer.children[1]);
    return t.leaf(outer.children[0]) == core_leaf{core_quoted_symbol{*quote}} &&
           t.leaf(inner.children[0]) == core_leaf{core_quoted_symbol{*x}} &&
           t.leaf(inner.children[1]) == core_leaf{core_nil{}};
}

constexpr auto quote_takes_exactly_one_argument() -> bool {
    return fails("(quote)") && fails("(quote a b)");
}

// Not yet representable as data, and said so rather than silently dropped.
constexpr auto deferred_quoted_syntax_is_diagnosed() -> bool {
    return fails("'`x");
}

// ------------------------------------------------------------------
// Definitions and non-local exit
// ------------------------------------------------------------------

// (defun f (x) x) is three nested nodes: a defun over a lambda over a block
// named for the function. The block is ANSI 3.1.2.1.2.2's implicit one, and
// the nesting is what lets each node say exactly one thing.
constexpr auto defun_nests_defun_lambda_block() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("(defun f (x) x)", symbols);
    auto const f = symbols.find("F");
    auto const x = symbols.find("X");
    if (!r.has_value() || !f || !x) {
        return false;
    }
    auto const &t = r.value();
    auto const &defun = t.branch(t.root());
    if (!std::holds_alternative<core_defun>(defun.tag) ||
        defun.children.size() != 1) {
        return false;
    }
    auto const &lambda = t.branch(defun.children[0]);
    if (!std::holds_alternative<core_lambda>(lambda.tag) ||
        lambda.children.size() != 1) {
        return false;
    }
    auto const &block = t.branch(lambda.children[0]);
    return std::get<core_defun>(defun.tag).name == *f &&
           std::get<core_lambda>(lambda.tag).params.size() == 1 &&
           std::get<core_lambda>(lambda.tag).params[0] == *x &&
           std::holds_alternative<core_block>(block.tag) &&
           std::get<core_block>(block.tag).name == *f &&
           block.children.size() == 1 &&
           t.leaf(block.children[0]) == core_leaf{core_variable{*x}};
}

// The name and the lambda list are *names*, not expressions, so neither is
// elaborated as one: `f` does not become an unbound variable reference, and
// a parameter does not become a lookup of itself.
constexpr auto a_function_name_is_not_an_expression() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("(defun f (x) 1)", symbols);
    if (!r.has_value()) {
        return false;
    }
    auto const &t = r.value();
    // defun, lambda, block, and the one literal. Nothing was emitted for the
    // name or for the parameter.
    return t.size() == 4;
}

constexpr auto defun_takes_a_body_of_any_length() -> bool {
    auto const empty = elaborated("(defun f ())");
    auto const several = elaborated("(defun f (x) 1 2 3)");
    return empty.has_value() &&
           empty.value().branch(empty.value().root()).children.size() == 1 &&
           several.has_value();
}

constexpr auto malformed_definitions_are_diagnosed() -> bool {
    return fails("(defun)") && fails("(defun f)") &&
           // The name must be a symbol, and NIL and T are constants.
           fails("(defun 1 (x) x)") && fails("(defun nil (x) x)") &&
           // The lambda list must be a list of symbols.
           fails("(defun f x x)") && fails("(defun f (1) x)") &&
           // A rest name must be followed by the end of this lambda-list
           // prefix.
           fails("(defun f (&rest x y) x)");
}

constexpr auto blocks_carry_their_name_in_the_tag() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("(block here 1 2)", symbols);
    auto const here = symbols.find("HERE");
    if (!r.has_value() || !here) {
        return false;
    }
    auto const &root = r.value().branch(r.value().root());
    return std::holds_alternative<core_block>(root.tag) &&
           std::get<core_block>(root.tag).name == *here &&
           root.children.size() == 2;
}

// return-from's value is optional; without one the node has no children at
// all, and the machine supplies nil.
constexpr auto return_from_takes_an_optional_value() -> bool {
    sym_table symbols;
    auto const with =
        elaborate_text("(block here (return-from here 1))", symbols);
    auto const without =
        elaborate_text("(block here (return-from here))", symbols);
    auto const here = symbols.find("HERE");
    if (!with.has_value() || !without.has_value() || !here) {
        return false;
    }
    auto const &exit = with.value().branch(
        with.value().branch(with.value().root()).children[0]);
    auto const &bare = without.value().branch(
        without.value().branch(without.value().root()).children[0]);
    return std::holds_alternative<core_return_from>(exit.tag) &&
           std::get<core_return_from>(exit.tag).name == *here &&
           exit.children.size() == 1 && bare.children.empty();
}

// Any symbol names a block, including NIL, T and keywords, though the atom
// pass made the first two constants. DIV-0023's witness.
constexpr auto any_symbol_names_a_block() -> bool {
    sym_table symbols;
    auto const nil_block =
        elaborate_text("(block nil (return-from nil 1))", symbols);
    auto const t_block = elaborate_text("(block t (return-from t))", symbols);
    auto const key_block =
        elaborate_text("(block :k (return-from :k 2))", symbols);
    auto const nil = symbols.find("NIL");
    auto const t = symbols.find("T");
    if (!nil_block.has_value() || !t_block.has_value() ||
        !key_block.has_value() || !nil || !t) {
        return false;
    }
    auto const named = [](auto const &r, symbol_id name) {
        auto const &root = r.value().branch(r.value().root());
        auto const &exit = r.value().branch(root.children[0]);
        return std::holds_alternative<core_block>(root.tag) &&
               std::get<core_block>(root.tag).name == name &&
               std::holds_alternative<core_return_from>(exit.tag) &&
               std::get<core_return_from>(exit.tag).name == name;
    };
    return named(nil_block, *nil) && named(t_block, *t) &&
           std::get<core_block>(
               key_block.value().branch(key_block.value().root()).tag)
               .name.valid();
}

constexpr auto malformed_exits_are_diagnosed() -> bool {
    return fails("(block)") && fails("(block 1 2)") && fails("(return-from)") &&
           fails("(return-from 1)") && fails("(return-from here 1 2)");
}

// unwind-protect's children are the protected form and then the cleanups,
// all of them ordinary expressions.
constexpr auto unwind_protect_is_protected_form_then_cleanups() -> bool {
    auto const r = elaborated("(unwind-protect 1 2 3)");
    if (!r.has_value()) {
        return false;
    }
    auto const &root = r.value().branch(r.value().root());
    auto const bare = elaborated("(unwind-protect 1)");
    return std::holds_alternative<core_unwind_protect>(root.tag) &&
           root.children.size() == 3 &&
           // ANSI's grammar is `unwind-protect protected-form cleanup-form*`,
           // so no cleanup at all is legal; no protected form is not.
           bare.has_value() &&
           bare.value().branch(bare.value().root()).children.size() == 1 &&
           fails("(unwind-protect)");
}

// MULTIPLE-VALUE-CALL is an indirect call whose argument forms spread.
constexpr auto multiple_value_call_spreads_its_arguments() -> bool {
    using smd::cl::core::core_invoke;
    auto const r = elaborated("(multiple-value-call #'f (g) 1)");
    if (!r.has_value()) {
        return false;
    }
    auto const &root = r.value().branch(r.value().root());
    return std::holds_alternative<core_invoke>(root.tag) &&
           std::get<core_invoke>(root.tag) == core_invoke{false, true} &&
           root.children.size() == 3 && fails("(multiple-value-call)") &&
           elaborated("(multiple-value-call #'f)").has_value();
}

// GO is an exit to its TAGBODY carrying the ordinal of the statement after
// the tag. Tags emit nothing, so a trailing tag's ordinal is one past the last.
constexpr auto go_is_an_exit_to_its_tagbody() -> bool {
    using smd::cl::core::core_tagbody;
    auto const r = elaborated("(tagbody (go end) a (f) end)");
    if (!r.has_value()) {
        return false;
    }
    auto const &tree = r.value();
    auto const &root = tree.branch(tree.root());
    if (!std::holds_alternative<core_tagbody>(root.tag) ||
        root.children.size() != 2) {
        return false;
    }
    auto const &exit = tree.branch(root.children[0]);
    auto const name = std::get<core_tagbody>(root.tag).name;
    return name.valid() && tree.is_children_before_parent() &&
           std::holds_alternative<core_return_from>(exit.tag) &&
           std::get<core_return_from>(exit.tag).name == name &&
           std::get<smd::cl::core::core_fixnum>(tree.leaf(exit.children[0]))
                   .value == 2;
}

constexpr auto a_go_needs_a_visible_tag() -> bool {
    return fails("(go a)") && fails("(tagbody (go b) a)") &&
           fails("(tagbody (tagbody a) (go a))") && fails("(tagbody a a)") &&
           fails("(tagbody '(tagbody a) (go a))") &&
           fails("(tagbody (go) a)") && fails("(tagbody (go 'a) a)") &&
           fails("(catch)") && fails("(throw 1)") && fails("(throw 1 2 3)") &&
           elaborated("(tagbody (tagbody (go a)) a)").has_value() &&
           elaborated("(tagbody (lambda () (go 1)) 1)").has_value() &&
           elaborated("(tagbody (go nil) ())").has_value();
}

// A special operator is only special because a symbol named it. Shadowing is
// not attempted here, but a name the source never mentions is not resolved
// at all, which is why recognition costs nothing per form.
constexpr auto an_unmentioned_operator_is_not_resolved() -> bool {
    sym_table symbols;
    auto const r = elaborate_text("(f 1)", symbols);
    return r.has_value() && !symbols.find("DEFUN").has_value() &&
           !symbols.find("UNWIND-PROTECT").has_value();
}

// Several top-level forms share one core arena, which is what lets a
// closure made by an earlier form name a node that is still there when a
// later form calls it.
constexpr auto several_forms_share_one_arena() -> bool {
    sym_table symbols;
    tree program;
    auto const first = read<datum_nodes, datum_list>("1", symbols);
    auto const second = read<datum_nodes, datum_list>("2", symbols);
    if (!first.has_value() || !second.has_value()) {
        return false;
    }
    auto const first_root = elaborate_into(first.value(), symbols, program);
    auto const second_root = elaborate_into(second.value(), symbols, program);
    return first_root.has_value() && second_root.has_value() &&
           first_root.value() == 0 && second_root.value() == 1 &&
           program.size() == 2;
}

// ------------------------------------------------------------------
// Error propagation
// ------------------------------------------------------------------

// The atom pass runs over the whole form before any structure is lowered,
// so an unexecutable atom is reported even where the structure around it
// would also have failed.
constexpr auto the_leftmost_atom_error_wins() -> bool {
    auto const r = elaborated("(if 1/2 1.5 x)");
    return !r.has_value() && std::string_view{r.error().message} ==
                                 "numeric tower literal is not yet executable";
}

// Capacity is diagnosed, never asserted: a form too big for the core tree
// it was asked to fill comes back as an error.
constexpr auto exhausted_capacity_is_an_error() -> bool {
    sym_table symbols;
    auto const form = read<datum_nodes, datum_list>("(f 1 2 3 4 5)", symbols);
    return form.has_value() &&
           !elaborate<4, 8>(form.value(), symbols).has_value();
}

constexpr auto too_many_subforms_is_an_error() -> bool {
    sym_table symbols;
    auto const form = read<datum_nodes, datum_list>("(f 1 2 3 4 5)", symbols);
    // Five arguments into a core node that holds three.
    return form.has_value() &&
           !elaborate<64, 3>(form.value(), symbols).has_value();
}

} // namespace

static_assert(elaborates_the_sample_core());
static_assert(self_evaluating_atoms());
static_assert(keywords_and_variables_carry_their_ids());
static_assert(string_literals_carry_their_own_characters());
static_assert(tower_literals_are_readable_but_not_executable());
static_assert(rational_literals_carry_their_spelling());
static_assert(deferred_syntax_is_diagnosed());
static_assert(calls_put_the_callee_in_the_tag());
static_assert(calls_may_take_no_arguments());
static_assert(conditionals_take_two_or_three_arms());
static_assert(sequences_lower_to_progn());
static_assert(a_form_head_must_name_a_function());
static_assert(both_spellings_of_quote_agree());
static_assert(quoting_changes_the_namespace_not_the_symbol());
static_assert(quoted_constants_are_the_constants());
static_assert(quoted_lists_are_hermetic_pairs());
static_assert(quoted_lists_do_not_call_cons());
static_assert(nested_quotation_materializes_the_operator());
static_assert(quote_takes_exactly_one_argument());
static_assert(deferred_quoted_syntax_is_diagnosed());
static_assert(vector_literals_are_hermetic_vectors());
static_assert(defun_nests_defun_lambda_block());
static_assert(a_function_name_is_not_an_expression());
static_assert(defun_takes_a_body_of_any_length());
static_assert(malformed_definitions_are_diagnosed());
static_assert(blocks_carry_their_name_in_the_tag());
static_assert(return_from_takes_an_optional_value());
static_assert(malformed_exits_are_diagnosed());
static_assert(any_symbol_names_a_block());
static_assert(go_is_an_exit_to_its_tagbody());
static_assert(multiple_value_call_spreads_its_arguments());
static_assert(a_go_needs_a_visible_tag());
static_assert(unwind_protect_is_protected_form_then_cleanups());
static_assert(an_unmentioned_operator_is_not_resolved());
static_assert(several_forms_share_one_arena());
static_assert(the_leftmost_atom_error_wins());
static_assert(exhausted_capacity_is_an_error());
static_assert(too_many_subforms_is_an_error());

TEST_CASE("ElaborateTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("ElaborateTest - ElaboratesTheSampleCore") {
    CHECK(elaborates_the_sample_core());
}

TEST_CASE("ElaborateTest - Atoms") {
    CHECK(self_evaluating_atoms());
    CHECK(keywords_and_variables_carry_their_ids());
    CHECK(string_literals_carry_their_own_characters());
    CHECK(tower_literals_are_readable_but_not_executable());
    CHECK(rational_literals_carry_their_spelling());
    CHECK(deferred_syntax_is_diagnosed());
}

TEST_CASE("ElaborateTest - CompoundForms") {
    CHECK(calls_put_the_callee_in_the_tag());
    CHECK(calls_may_take_no_arguments());
    CHECK(conditionals_take_two_or_three_arms());
    CHECK(sequences_lower_to_progn());
    CHECK(a_form_head_must_name_a_function());
}

TEST_CASE("ElaborateTest - Quotation") {
    CHECK(both_spellings_of_quote_agree());
    CHECK(quoting_changes_the_namespace_not_the_symbol());
    CHECK(quoted_constants_are_the_constants());
    CHECK(quoted_lists_are_hermetic_pairs());
    CHECK(quoted_lists_do_not_call_cons());
    CHECK(nested_quotation_materializes_the_operator());
    CHECK(quote_takes_exactly_one_argument());
    CHECK(deferred_quoted_syntax_is_diagnosed());
    CHECK(vector_literals_are_hermetic_vectors());
}

TEST_CASE("ElaborateTest - Definitions") {
    CHECK(defun_nests_defun_lambda_block());
    CHECK(a_function_name_is_not_an_expression());
    CHECK(defun_takes_a_body_of_any_length());
    CHECK(malformed_definitions_are_diagnosed());
}

TEST_CASE("ElaborateTest - NonLocalExit") {
    CHECK(blocks_carry_their_name_in_the_tag());
    CHECK(return_from_takes_an_optional_value());
    CHECK(malformed_exits_are_diagnosed());
    CHECK(any_symbol_names_a_block());
    CHECK(go_is_an_exit_to_its_tagbody());
    CHECK(multiple_value_call_spreads_its_arguments());
    CHECK(a_go_needs_a_visible_tag());
    CHECK(unwind_protect_is_protected_form_then_cleanups());
}

TEST_CASE("ElaborateTest - ProgramArena") {
    CHECK(an_unmentioned_operator_is_not_resolved());
    CHECK(several_forms_share_one_arena());
}

TEST_CASE("ElaborateTest - ErrorPropagation") {
    CHECK(the_leftmost_atom_error_wins());
    CHECK(exhausted_capacity_is_an_error());
    CHECK(too_many_subforms_is_an_error());
}

namespace {
constexpr auto function_names_use_the_function_namespace() -> bool {
    sym_table symbols;
    auto const short_form = elaborate_text("#'f", symbols);
    auto const long_form = elaborate_text("(function f)", symbols);
    auto const f = symbols.find("F");
    return short_form.has_value() && long_form.has_value() && f &&
           short_form.value().leaf(short_form.value().root()) ==
               core_leaf{smd::cl::core::core_function{*f}} &&
           long_form.value().leaf(long_form.value().root()) ==
               core_leaf{smd::cl::core::core_function{*f}};
}

constexpr auto malformed_functions_are_diagnosed() -> bool {
    return fails("(function)") && fails("(function f g)") &&
           fails("(function 42)") && fails("#'(progn 1)") &&
           fails("(lambda)") && fails("(lambda (x x) x)") &&
           fails("((if t (lambda () 1) (lambda () 2)))");
}
} // namespace
static_assert(function_names_use_the_function_namespace());
static_assert(malformed_functions_are_diagnosed());

TEST_CASE("ElaborateTest - FunctionValues") {
    CHECK(function_names_use_the_function_namespace());
    CHECK(malformed_functions_are_diagnosed());
}

namespace {
constexpr auto initializers_are_owned_lambda_children() -> bool {
    sym_table symbols;
    auto const result = elaborate_text(
        "(lambda (a &optional (b (+ a 1) p) c &rest xs) b)", symbols);
    if (!result.has_value()) {
        return false;
    }
    auto const &program = result.value();
    auto const &branch = program.branch(program.root());
    auto const &lambda = std::get<core_lambda>(branch.tag);
    return lambda.params.size() == 1 && lambda.bindings.size() == 2 &&
           lambda.bindings[0].name == *symbols.find("B") &&
           lambda.bindings[0].supplied == *symbols.find("P") &&
           lambda.bindings[0].initializer == 0 &&
           lambda.bindings[1].initializer == -1 &&
           lambda.rest == *symbols.find("XS") && branch.children.size() == 2 &&
           std::holds_alternative<core_call>(
               program.branch(branch.children[0]).tag) &&
           std::holds_alternative<core_progn>(
               program.branch(branch.children[1]).tag);
}
} // namespace

static_assert(initializers_are_owned_lambda_children());
TEST_CASE("ElaborateTest - InitializersAreOwnedLambdaChildren") {
    CHECK(initializers_are_owned_lambda_children());
}

namespace {
constexpr auto local_binding_lowering_preserves_leaf_order() -> bool {
    auto const lowered = elaborated("(let (a (b 2)) 9)");
    if (!lowered.has_value()) {
        return false;
    }
    auto const &program = lowered.value();
    auto const &call = program.branch(program.root());
    auto trace =
        program.leaves() | std::views::transform([](core_leaf const &leaf) {
            auto const *number = std::get_if<core_fixnum>(&leaf);
            return number ? number->value : -1;
        });
    return std::get<smd::cl::core::core_invoke>(call.tag).callee_last &&
           call.children.size() == 3 &&
           std::get<core_lambda>(program.branch(call.children[2]).tag)
                   .params.size() == 2 &&
           std::ranges::equal(trace, std::array{-1, 2, 9});
}
} // namespace
static_assert(local_binding_lowering_preserves_leaf_order());
TEST_CASE("ElaborateTest - LocalBindingLoweringPreservesLeafOrder") {
    CHECK(local_binding_lowering_preserves_leaf_order());
}
