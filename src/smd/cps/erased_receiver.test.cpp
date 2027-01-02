// src/smd/cps/erased_receiver.test.cpp                               -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/erased_receiver.hpp> // test 2nd include OK

#include <smd/cps/instructions.hpp>
#include <smd/cps/run_program.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace ex = beman::execution;

using smd::cps::continuation_frame;
using smd::cps::erased_receiver;
using smd::cps::no_error;
using smd::cps::receiver_frame;
using smd::cps::recording_receiver;
using smd::cps::x_environment;

namespace {

enum class fault : unsigned char { none, unbound };

/// Records either completion.
struct either_receiver {
    using receiver_concept = ex::receiver_tag;

    std::optional<int> *value;
    fault *error;

    constexpr auto set_value(int result) && noexcept -> void {
        *value = result;
    }
    constexpr auto set_error(fault result) && noexcept -> void {
        *error = result;
    }
};

struct text_receiver {
    using receiver_concept = ex::receiver_tag;
    std::string *text;
    constexpr auto set_value(std::string result) && noexcept -> void {
        *text = std::move(result);
    }
};

/// A frame with two continuations.
struct two_ways : continuation_frame<x_environment> {
    struct doubled {
        using receiver_concept = ex::receiver_tag;
        two_ways *frame;
        constexpr auto set_value(this doubled self, int value) noexcept
            -> void {
            self.frame->result = 2 * value;
        }
    };
    struct negated {
        using receiver_concept = ex::receiver_tag;
        two_ways *frame;
        constexpr auto set_value(this negated self, int value) noexcept
            -> void {
            self.frame->result = -value;
        }
    };

    int result = 0;
};

using in_x = erased_receiver<int, no_error, x_environment>;

constexpr auto through_two_ways(bool negate) -> int {
    two_ways frame{{x_environment{5}}};
    in_x const receiver = negate ? in_x::to<two_ways::negated>(frame)
                                 : in_x::to<two_ways::doubled>(frame);
    receiver.set_value(smd::cps::get_x(receiver.get_env()));
    return frame.result;
}

constexpr auto through_recording(int value) -> std::optional<int> {
    std::optional<int> result;
    receiver_frame<recording_receiver<ex::env<>>, int> frame{
        recording_receiver<ex::env<>>{&result, {}}};
    frame.erased().set_value(value);
    return result;
}

constexpr auto fails() -> bool {
    std::optional<int> value;
    fault error{};
    receiver_frame<either_receiver, int, fault> frame{
        either_receiver{&value, &error}};
    frame.erased().set_error(fault::unbound);
    return !value.has_value() && error == fault::unbound;
}

constexpr auto succeeds() -> bool {
    std::optional<int> value;
    fault error{};
    receiver_frame<either_receiver, int, fault> frame{
        either_receiver{&value, &error}};
    frame.erased().set_value(3);
    return value == 3 && error == fault::none;
}

constexpr auto passes_text() -> bool {
    std::string text;
    receiver_frame<text_receiver, std::string> frame{text_receiver{&text}};
    frame.erased().set_value(std::string(40, 'a'));
    return text == std::string(40, 'a');
}

} // namespace

TEST_CASE("ErasedReceiverTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("ErasedReceiverTest - IsAReceiverOfTwoWords") {
    using fallible = erased_receiver<int, fault>;
    static_assert(ex::receiver<erased_receiver<int>>);
    static_assert(
        ex::receiver_of<erased_receiver<int>,
                        ex::completion_signatures<ex::set_value_t(int)>>);
    static_assert(
        ex::receiver_of<fallible,
                        ex::completion_signatures<ex::set_value_t(int),
                                                  ex::set_error_t(fault)>>);
    static_assert(
        !ex::receiver_of<erased_receiver<int>,
                         ex::completion_signatures<ex::set_error_t(fault)>>);

    static_assert(sizeof(erased_receiver<int>) == 2 * sizeof(void *));
    static_assert(sizeof(fallible) == 2 * sizeof(void *));
    static_assert(sizeof(in_x) == 2 * sizeof(void *));
    static_assert(std::is_trivially_copyable_v<fallible>);
    SUCCEED();
}

TEST_CASE("ErasedReceiverTest - AnswersWithTheProgramsEnvironment") {
    static_assert(
        std::same_as<std::remove_cvref_t<ex::env_of_t<in_x>>, x_environment>);
    two_ways frame{{x_environment{5}}};
    in_x const receiver = in_x::to<two_ways::doubled>(frame);
    CHECK(smd::cps::get_x(ex::get_env(receiver)) == 5);
}

TEST_CASE("ErasedReceiverTest - OneFrameHasManyContinuations") {
    static_assert(through_two_ways(false) == 10);
    static_assert(through_two_ways(true) == -5);
    CHECK(through_two_ways(false) == 10);
    CHECK(through_two_ways(true) == -5);
}

TEST_CASE("ErasedReceiverTest - AnyReceiverCanBeErased") {
    static_assert(through_recording(42) == 42);
    CHECK(through_recording(42) == 42);
}

TEST_CASE("ErasedReceiverTest - ErrorsHaveTheirOwnWayIn") {
    static_assert(fails());
    static_assert(succeeds());
    CHECK(fails());
    CHECK(succeeds());
}

TEST_CASE("ErasedReceiverTest - ValueMayHaveADestructor") {
    static_assert(passes_text());
    CHECK(passes_text());
}
