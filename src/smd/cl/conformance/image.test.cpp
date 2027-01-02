// src/smd/cl/conformance/image.test.cpp                           -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/conformance/image.hpp>
#include <smd/cl/conformance/image.hpp> // test 2nd include OK

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <variant>

using smd::cl::conformance::call_function;
using smd::cl::conformance::call_function_in_place;
using smd::cl::conformance::evaluate_program;
using smd::cl::conformance::program_report;
using smd::cl::conformance::with_growing_storage;
using smd::cl::eval::nil_value;
using smd::cl::eval::outcome;
using smd::cl::eval::value;
using smd::cl::eval::value_fixnum;
using smd::cl::eval::value_string;

namespace {

constexpr auto fixnum(int n) -> value { return value{value_fixnum{n}}; }

// Calls @p name in @p image on the fixnums @p args and says whether the
// call completed with the fixnum @p expected.
template <class Image, std::size_t N>
constexpr auto calling_yields(Image const &image, std::string_view name,
                              std::array<int, N> const &args, int expected)
    -> bool {
    std::array<value, N> values{};
    std::ranges::transform(args, values.begin(), fixnum);
    auto const done =
        call_function(image, name, std::span<value const>{values}).how;
    return done.is_value() && done.as_value() == fixnum(expected);
}

// Two programs that only define things. Each is an image: it is built
// here, by the compiler, and called below by the compiler and again by the
// machine in the test executable.
constexpr program_report arithmetic =
    evaluate_program("(defun fact (n) (if (< n 2) 1 (* n (fact (- n 1))))) "
                     "(defun add3 (a b c) (+ a b c))");

constexpr std::string_view counter_source =
    "(defvar *count* 0) "
    "(defun bump (by) (setq *count* (+ *count* by)))";
constexpr program_report counter = evaluate_program(counter_source);

constexpr auto a_defined_function_is_called() -> bool {
    return calling_yields(arithmetic, "FACT", std::array{10}, 3628800) &&
           calling_yields(arithmetic, "ADD3", std::array{1, 2, 3}, 6);
}

// A builtin is a function in the image like any other.
constexpr auto a_builtin_is_called() -> bool {
    return calling_yields(arithmetic, "+", std::array{2, 3}, 5);
}

// The call runs in a copy. What it changes is in the image it returns and
// not in the image it was given.
constexpr auto a_call_leaves_its_image_as_it_was() -> bool {
    std::array const one{fixnum(1)};
    auto const once = call_function(counter, "BUMP", one);
    auto const twice = call_function(once, "BUMP", one);
    auto const again = call_function(counter, "BUMP", one);
    return once.how.is_value() && once.how.as_value() == fixnum(1) &&
           twice.how.is_value() && twice.how.as_value() == fixnum(2) &&
           again.how.is_value() && again.how.as_value() == fixnum(1);
}

constexpr auto a_missing_function_is_an_error() -> bool {
    std::array<value, 0> const none{};
    auto const unknown = call_function(arithmetic, "NO-SUCH-FUNCTION", none);
    // COUNTER has *COUNT* as a variable and not as a function.
    auto const variable = call_function(counter, "*COUNT*", none);
    return unknown.how.is_error() && variable.how.is_error();
}

constexpr auto a_call_with_too_few_arguments_is_an_error() -> bool {
    std::array<value, 0> const none{};
    return call_function(arithmetic, "FACT", none).how.is_error();
}

// A closure kept in the image captured a block that has exited. Calling it
// later is the error it would have been in the run that made it, and not
// an exit from a block the later call is in. AGAIN is inside four blocks
// when it calls the closure, so a machine that numbered its activations
// from the wrong place would give one of them the number the closure
// holds.
constexpr std::string_view stale_exit =
    "(defun make () (block b (lambda () (return-from b 1)))) "
    "(defvar *k* (make)) "
    "(defun remake () (setq *k* (make)) 0) "
    "(defun again () "
    "  (block b (block b (block b (block b (funcall *k*) 2)))))";

constexpr auto target_had_exited(program_report const &called) -> bool {
    return called.how.is_error() &&
           std::string_view{called.how.as_error().message}.contains(
               "already exited");
}

constexpr auto an_exited_block_stays_exited() -> bool {
    std::array<value, 0> const none{};
    auto const image = evaluate_program(stale_exit);
    // The closure was made while the image was built.
    auto const later = call_function(image, "AGAIN", none);
    // The closure was made by an earlier call, and the image that call
    // returned carries the count the next call goes on from.
    auto const remade = call_function(image, "REMAKE", none);
    auto const after = call_function(remade, "AGAIN", none);
    return target_had_exited(later) && remade.how.is_value() &&
           target_had_exited(after);
}

constexpr auto a_failed_image_is_not_called() -> bool {
    std::array<value, 0> const none{};
    auto const failed = evaluate_program("(defun f () 1) (car 2)");
    return failed.how.is_error() &&
           call_function(failed, "F", none).how.is_error();
}

// ------------------------------------------------------------------
// An image whose storage grows
// ------------------------------------------------------------------

// BIG makes a list of n conses in n calls, and DEPTH is n calls deep.
constexpr std::string_view hungry =
    "(defun count-up (n acc) "
    "  (if (= n 0) acc (count-up (- n 1) (cons n acc)))) "
    "(defun big (n) (car (count-up n nil))) "
    "(defun depth (n) (if (= n 0) 0 (+ 1 (depth (- n 1)))))";

// Says whether calling @p name in @p image on @p n is the error whose
// message holds @p text.
template <class Image>
constexpr auto calling_fails_with(Image const &image, std::string_view name,
                                  int n, std::string_view text) -> bool {
    std::array<value, 1> const args{fixnum(n)};
    auto const done = call_function(image, name, args).how;
    return done.is_error() &&
           std::string_view{done.as_error().message}.contains(text);
}

// The default image has 1024 cells, environments included, and the call
// wants more. The same image with storage that grows has them.
constexpr auto a_call_outgrows_a_fixed_heap_and_not_a_growing_one() -> bool {
    auto const image = evaluate_program(hungry);
    return calling_fails_with(image, "BIG", 400, "heap is full") &&
           calling_yields(with_growing_storage(image), "BIG", std::array{400},
                          1);
}

// The default image has 256 frames.
constexpr auto a_call_recurses_past_a_fixed_stack_and_not_a_growing_one()
    -> bool {
    auto const image = evaluate_program(hungry);
    return calling_fails_with(image, "DEPTH", 300, "control stack overflow") &&
           calling_yields(with_growing_storage(image), "DEPTH", std::array{300},
                          300);
}

// What the image held is in the grown image under the handles it had: a
// string the program made reads the same, a function it defined is called,
// and a call that fits gives what it gives in the image.
constexpr auto a_grown_image_holds_what_the_image_held() -> bool {
    auto const image = evaluate_program("(defvar *kept* \"kept\") "
                                        "(defun kept () *kept*) "
                                        "(defun twice (n) (* 2 n))");
    auto const grown = with_growing_storage(image);
    auto const read = call_function(grown, "KEPT", {});
    if (!read.how.is_value()) {
        return false;
    }
    auto const *const text = std::get_if<value_string>(&read.how.as_value());
    return text != nullptr && read.store.string(text->ref) == "kept" &&
           calling_yields(grown, "TWICE", std::array{21}, 42) &&
           calling_yields(image, "TWICE", std::array{21}, 42);
}

// A call into a grown image returns a grown image, and the next call goes
// on from it.
constexpr auto a_grown_image_is_called_again() -> bool {
    auto const grown = with_growing_storage(
        evaluate_program("(defvar *all* nil) "
                         "(defun note (n) (setq *all* (cons n *all*)) n) "
                         "(defun noted () (car *all*))"));
    std::array<value, 1> const seven{fixnum(7)};
    auto const once = call_function(grown, "NOTE", seven);
    return once.how.is_value() &&
           calling_yields(once, "NOTED", std::array<int, 0>{}, 7);
}

// ------------------------------------------------------------------
// A call in the image itself
// ------------------------------------------------------------------

constexpr auto yielded(outcome const &done, int expected) -> bool {
    return done.is_value() && done.as_value() == fixnum(expected);
}

// The call changes the image it is given, and the next call goes on from
// it.
constexpr auto a_call_in_place_changes_its_image() -> bool {
    auto image = evaluate_program(counter_source);
    std::array const one{fixnum(1)};
    auto const once = call_function_in_place(image, "BUMP", one);
    auto const twice = call_function_in_place(image, "BUMP", one);
    return yielded(once, 1) && yielded(twice, 2);
}

constexpr std::string_view text_and_lists =
    "(defun shout (s) (string-upcase s)) "
    "(defun total (xs) (if (null xs) 0 (+ (car xs) (total (cdr xs))))) "
    "(defun doubled (xs) (mapcar (lambda (x) (* 2 x)) xs))";

// Makes the list of the fixnums @p items in @p image, or nothing if the
// image has no room for it.
template <class Image, std::size_t N>
constexpr auto list_in(Image &image, std::array<int, N> const &items)
    -> std::optional<value> {
    return std::ranges::fold_left(items | std::views::reverse,
                                  std::optional<value>{nil_value(image.known)},
                                  [&image](std::optional<value> const &rest,
                                           int item) -> std::optional<value> {
                                      if (!rest) {
                                          return std::nullopt;
                                      }
                                      auto const cell =
                                          image.store.cons(fixnum(item), *rest);
                                      return cell.has_value()
                                                 ? std::optional{cell.value()}
                                                 : std::nullopt;
                                  });
}

// A string is made in the image's heap and passed, and the string the call
// returns is read from the image's heap.
template <class Image>
constexpr auto a_string_goes_in_and_comes_out(Image image) -> bool {
    auto const quiet = image.store.make_string("hello");
    if (!quiet.has_value()) {
        return false;
    }
    std::array const args{quiet.value()};
    auto const done = call_function_in_place(image, "SHOUT", args);
    if (!done.is_value()) {
        return false;
    }
    auto const *loud = std::get_if<value_string>(&done.as_value());
    return loud != nullptr && image.store.string(loud->ref) == "HELLO" &&
           image.store.string(std::get<value_string>(quiet.value()).ref) ==
               "hello";
}

// The same for a list.
template <class Image>
constexpr auto a_list_goes_in_and_comes_out(Image image) -> bool {
    auto const items = list_in(image, std::array{1, 2, 3});
    if (!items) {
        return false;
    }
    std::array const args{*items};
    auto const sum = call_function_in_place(image, "TOTAL", args);
    auto const twice = call_function_in_place(image, "DOUBLED", args);
    return yielded(sum, 6) && twice.is_value() &&
           std::ranges::equal(image.store.list(twice.as_value()),
                              std::array{fixnum(2), fixnum(4), fixnum(6)});
}

constexpr auto an_argument_with_storage_is_made_in_the_image() -> bool {
    auto const image = evaluate_program(text_and_lists);
    return a_string_goes_in_and_comes_out(image) &&
           a_list_goes_in_and_comes_out(image);
}

// FAIL-BOUND fails with *DEPTH* bound to 5 and having noted that it ran.
constexpr std::string_view failing = "(defvar *depth* 0) "
                                     "(defvar *ran* 0) "
                                     "(defun fail-bound () "
                                     "  (setq *ran* (+ *ran* 1)) "
                                     "  (let ((*depth* 5)) (car *depth*))) "
                                     "(defun depth-now () *depth*) "
                                     "(defun ran () *ran*)";

// An image can still be called after a call into it failed. The binding
// the failed call made is undone, and the assignment it made is not.
constexpr auto an_image_is_called_again_after_a_call_failed_in_it() -> bool {
    std::array<value, 0> const none{};
    auto image = evaluate_program(failing);
    auto const failed = call_function_in_place(image, "FAIL-BOUND", none);
    auto const missing = call_function_in_place(image, "NO-SUCH", none);
    return failed.is_error() && missing.is_error() && image.how.is_value() &&
           yielded(call_function_in_place(image, "DEPTH-NOW", none), 0) &&
           yielded(call_function_in_place(image, "RAN", none), 1);
}

// An image whose program failed is not called in place either.
constexpr auto a_failed_image_is_not_called_in_place() -> bool {
    std::array<value, 0> const none{};
    auto failed = evaluate_program("(defun f () 1) (car 2)");
    return call_function_in_place(failed, "F", none).is_error();
}

// The count of activations is carried from one call in place to the next,
// as it is from a call's copy to the call into it.
constexpr auto an_exited_block_stays_exited_in_place() -> bool {
    std::array<value, 0> const none{};
    auto image = evaluate_program(stale_exit);
    auto const remade = call_function_in_place(image, "REMAKE", none);
    auto const after = call_function_in_place(image, "AGAIN", none);
    return remade.is_value() && after.is_error() &&
           std::string_view{after.as_error().message}.contains(
               "already exited");
}

// A grown image is called in place as a fixed one is. BIG of 400 is the
// call that a fixed image has no room for, above.
constexpr auto a_grown_image_is_called_in_place() -> bool {
    auto grown = with_growing_storage(evaluate_program(hungry));
    std::array const many{fixnum(400)};
    auto const texts = with_growing_storage(evaluate_program(text_and_lists));
    return yielded(call_function_in_place(grown, "BIG", many), 1) &&
           yielded(call_function_in_place(grown, "BIG", many), 1) &&
           a_string_goes_in_and_comes_out(texts) &&
           a_list_goes_in_and_comes_out(texts);
}

} // namespace

static_assert(a_defined_function_is_called());
static_assert(a_builtin_is_called());
static_assert(a_call_leaves_its_image_as_it_was());
static_assert(a_missing_function_is_an_error());
static_assert(a_call_with_too_few_arguments_is_an_error());
static_assert(an_exited_block_stays_exited());
static_assert(a_failed_image_is_not_called());
static_assert(a_call_outgrows_a_fixed_heap_and_not_a_growing_one());
static_assert(a_call_recurses_past_a_fixed_stack_and_not_a_growing_one());
static_assert(a_grown_image_holds_what_the_image_held());
static_assert(a_grown_image_is_called_again());
static_assert(a_call_in_place_changes_its_image());
static_assert(an_argument_with_storage_is_made_in_the_image());
static_assert(an_image_is_called_again_after_a_call_failed_in_it());
static_assert(a_failed_image_is_not_called_in_place());
static_assert(an_exited_block_stays_exited_in_place());
static_assert(a_grown_image_is_called_in_place());

TEST_CASE("ImageTest - HeaderIsIdempotent") { REQUIRE(true); }

// The images above were built by the compiler. Here the machine that runs
// them is ordinary code in this executable.
TEST_CASE("ImageTest - AnImageBuiltByTheCompilerRunsAtRunTime") {
    CHECK(a_defined_function_is_called());
    CHECK(a_builtin_is_called());
    CHECK(a_call_leaves_its_image_as_it_was());
}

TEST_CASE("ImageTest - CallsThatCannotBeMade") {
    CHECK(a_missing_function_is_an_error());
    CHECK(a_call_with_too_few_arguments_is_an_error());
}

TEST_CASE("ImageTest - AnExitedBlockStaysExited") {
    CHECK(an_exited_block_stays_exited());
}

TEST_CASE("ImageTest - AnImageWhoseStorageGrows") {
    CHECK(a_call_outgrows_a_fixed_heap_and_not_a_growing_one());
    CHECK(a_call_recurses_past_a_fixed_stack_and_not_a_growing_one());
    CHECK(a_grown_image_holds_what_the_image_held());
    CHECK(a_grown_image_is_called_again());
}

TEST_CASE("ImageTest - ACallInTheImageItself") {
    CHECK(a_call_in_place_changes_its_image());
    CHECK(an_argument_with_storage_is_made_in_the_image());
    CHECK(an_image_is_called_again_after_a_call_failed_in_it());
    CHECK(a_failed_image_is_not_called_in_place());
    CHECK(an_exited_block_stays_exited_in_place());
    CHECK(a_grown_image_is_called_in_place());
}
