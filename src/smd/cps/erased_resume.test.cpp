// src/smd/cps/erased_resume.test.cpp                                 -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// A function body that awaits a host sender which completes on another
// thread. It is runtime only: nothing about another thread is constant.

#include <smd/cps/erased_receiver.hpp>
#include <smd/cps/erased_sender.hpp>
#include <smd/cps/frame_arena.hpp>
#include <smd/cps/instructions.hpp>

#include <beman/execution/execution.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <thread>
#include <tuple>
#include <utility>

namespace ex = beman::execution;

using smd::cps::arena_environment;
using smd::cps::calling_frame;
using smd::cps::erased_sender;
using smd::cps::frame_arena;
using smd::cps::no_error;

namespace {

/// A thread that runs a `run_loop` until it is told to finish.
class worker {
  public:
    worker() : thread_{[this] { loop_.run(); }} {}
    worker(worker &&) = delete;
    ~worker() { loop_.finish(); }

    auto scheduler() { return loop_.get_scheduler(); }
    auto id() const { return thread_.get_id(); }

  private:
    ex::run_loop loop_;
    std::jthread thread_;
};

/// `await_host() = 1 + (host + host)`, where `host` completes on the worker.
/// Its one frame is suspended twice.
template <class Env>
struct await_host {
    using sender_concept = ex::sender_tag;

    template <class Receiver>
    class state : public calling_frame<int, no_error, Env> {
      public:
        using operation_state_concept = ex::operation_state_tag;

        state(worker &host, std::thread::id *resumed_on, Receiver receiver)
            : calling_frame<int, no_error,
                            Env>{smd::cps::detail::make_environment<Env>(
                  receiver)},
              host_{&host}, resumed_on_{resumed_on},
              receiver_{std::move(receiver)} {}
        state(state &&) = delete;

        auto start() & noexcept -> void { call<first_returned>(); }

      private:
        struct first_returned {
            using receiver_concept = ex::receiver_tag;
            state *frame;
            auto set_value(this first_returned self, int value) noexcept
                -> void {
                self.frame->close_call();
                self.frame->first_ = value;
                self.frame->template call<second_returned>();
            }
        };
        struct second_returned {
            using receiver_concept = ex::receiver_tag;
            state *frame;
            auto set_value(this second_returned self, int value) noexcept
                -> void {
                self.frame->close_call();
                *self.frame->resumed_on_ = std::this_thread::get_id();
                smd::cps::detail::deliver_value(
                    std::move(self.frame->receiver_),
                    1 + self.frame->first_ + value);
            }
        };

        template <class Continuation>
        auto call() noexcept -> void {
            this->template open_call<Continuation>(
                ex::schedule(host_->scheduler()) |
                ex::then([]() noexcept { return 20; }));
            this->start_call();
        }

        worker *host_;
        std::thread::id *resumed_on_;
        int first_ = 0;
        Receiver receiver_;
    };

    worker *host;
    std::thread::id *resumed_on;

    template <class Self, class... Outer>
    static consteval auto get_completion_signatures()
        -> ex::completion_signatures<ex::set_value_t(int)> {
        return {};
    }
    template <class Receiver>
    auto connect(Receiver receiver) const -> state<Receiver> {
        return {*host, resumed_on, std::move(receiver)};
    }
};

} // namespace

TEST_CASE("ErasedResumeTest - BodyResumesOnAnotherThread") {
    worker host;
    std::thread::id resumed_on;

    await_host<ex::env<>> body{&host, &resumed_on};
    auto const result = ex::sync_wait(erased_sender<int>{body});
    REQUIRE(result.has_value());
    CHECK(std::get<0>(*result) == 41);
    CHECK(resumed_on == host.id());
    CHECK(resumed_on != std::this_thread::get_id());
}

TEST_CASE("ErasedResumeTest - ArenaFramesAreReleasedOnTheOtherThread") {
    alignas(16) std::array<std::byte, 4096> storage;
    frame_arena arena{storage};
    worker host;
    std::thread::id resumed_on;

    using in_arena = erased_sender<int, no_error, arena_environment>;
    await_host<arena_environment> body{&host, &resumed_on};
    auto const result =
        ex::sync_wait(ex::write_env(in_arena{body}, arena_environment{arena}));
    REQUIRE(result.has_value());
    CHECK(std::get<0>(*result) == 41);
    CHECK(resumed_on == host.id());
    CHECK(arena.used() == 0);
}

TEST_CASE("ErasedResumeTest - TwoSuspendedBodiesRunTogether") {
    worker one;
    worker other;
    std::thread::id first;
    std::thread::id second;

    await_host<ex::env<>> left{&one, &first};
    await_host<ex::env<>> right{&other, &second};
    auto const result = ex::sync_wait(
        ex::when_all(erased_sender<int>{left}, erased_sender<int>{right}));
    REQUIRE(result.has_value());
    CHECK(*result == std::tuple{41, 41});
    CHECK(first == one.id());
    CHECK(second == other.id());
}
