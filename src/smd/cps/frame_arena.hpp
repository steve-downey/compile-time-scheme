// src/smd/cps/frame_arena.hpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_FRAME_ARENA_HPP
#define SRC_SMD_CPS_FRAME_ARENA_HPP

#include <beman/execution/execution.hpp>

#include <cassert>
#include <concepts>
#include <cstddef>
#include <span>
#include <utility>

/// Last-in-first-out storage for the frames of called functions, and the way
/// a call finds it.
namespace smd::cps {

/// A stack of frames in storage that somebody else owns.
///
/// Calls made by one line of control return in the opposite order, so a
/// frame is released by moving one pointer back. Two programs that run at
/// the same time, as under `when_all`, need an arena each.
///
/// It is for runtime only. A constant expression cannot make an object in
/// storage of another type.
class frame_arena {
  public:
    /// An arena over @p storage, which must outlive it.
    /// @pre The storage is aligned to @ref unit.
    constexpr explicit frame_arena(std::span<std::byte> storage) noexcept;
    frame_arena(frame_arena &&) = delete;

    /// The alignment of every frame. Sizes are rounded up to it.
    static constexpr std::size_t unit = alignof(std::max_align_t);

    /// Takes @p size bytes aligned to @p alignment, or returns null if they
    /// are not there or the alignment is more than @ref unit.
    [[nodiscard]] auto allocate(std::size_t size,
                                std::size_t alignment) noexcept -> void *;

    /// Gives back the @p size bytes at @p frame.
    /// @pre They are the ones most recently taken and not given back.
    auto release(void *frame, std::size_t size) noexcept -> void;

    /// How many bytes are in use.
    [[nodiscard]] auto used() const noexcept -> std::size_t;

  private:
    /// The bytes a frame of @p size takes.
    [[nodiscard]] static constexpr auto rounded(std::size_t size) noexcept
        -> std::size_t;

    std::span<std::byte> storage_;
    std::byte *top_;
};

/// The environment query for the arena that frames go in.
struct get_frame_arena_t {
    /// Asks @p env for the arena.
    template <class Env>
        requires requires(Env const &env, get_frame_arena_t self) {
            { env.query(self) } noexcept -> std::same_as<frame_arena &>;
        }
    constexpr auto operator()(Env const &env) const noexcept -> frame_arena &;

    /// Says that this query passes through adaptors.
    constexpr auto
    query(beman::execution::forwarding_query_t const &) const noexcept -> bool;
};

/// The query object.
inline constexpr get_frame_arena_t get_frame_arena{};

/// An environment that says where frames go.
template <class Env>
concept supplies_frame_arena =
    std::invocable<get_frame_arena_t const &, Env const &>;

/// An environment holding nothing but an arena.
class arena_environment {
  public:
    /// Offers @p arena.
    constexpr explicit arena_environment(frame_arena &arena) noexcept;

    /// Offers the arena that @p other offers.
    template <supplies_frame_arena Env>
        requires(!std::same_as<Env, arena_environment>)
    constexpr explicit arena_environment(Env const &other) noexcept;

    /// Answers @ref get_frame_arena.
    [[nodiscard]] constexpr auto query(get_frame_arena_t) const noexcept
        -> frame_arena &;

  private:
    frame_arena *arena_;
};

} // namespace smd::cps

constexpr smd::cps::frame_arena::frame_arena(
    std::span<std::byte> storage) noexcept
    : storage_{storage}, top_{storage.data()} {}

inline auto smd::cps::frame_arena::allocate(std::size_t size,
                                            std::size_t alignment) noexcept
    -> void * {
    if (alignment > unit || rounded(size) > storage_.size() - used()) {
        return nullptr;
    }
    return std::exchange(top_, top_ + rounded(size));
}

inline auto smd::cps::frame_arena::release(void *frame,
                                           std::size_t size) noexcept -> void {
    assert(static_cast<std::byte *>(frame) + rounded(size) == top_ &&
           "frames are released in the opposite order to their allocation");
    static_cast<void>(size);
    top_ = static_cast<std::byte *>(frame);
}

constexpr auto smd::cps::frame_arena::rounded(std::size_t size) noexcept
    -> std::size_t {
    return (size + unit - 1) / unit * unit;
}

inline auto smd::cps::frame_arena::used() const noexcept -> std::size_t {
    return static_cast<std::size_t>(top_ - storage_.data());
}

template <class Env>
    requires requires(Env const &env, smd::cps::get_frame_arena_t self) {
        { env.query(self) } noexcept -> std::same_as<smd::cps::frame_arena &>;
    }
constexpr auto
smd::cps::get_frame_arena_t::operator()(Env const &env) const noexcept
    -> frame_arena & {
    return env.query(*this);
}

constexpr auto smd::cps::get_frame_arena_t::query(
    beman::execution::forwarding_query_t const &) const noexcept -> bool {
    return true;
}

constexpr smd::cps::arena_environment::arena_environment(
    frame_arena &arena) noexcept
    : arena_{&arena} {}

template <smd::cps::supplies_frame_arena Env>
    requires(!std::same_as<Env, smd::cps::arena_environment>)
constexpr smd::cps::arena_environment::arena_environment(
    Env const &other) noexcept
    : arena_{&get_frame_arena(other)} {}

constexpr auto
smd::cps::arena_environment::query(get_frame_arena_t) const noexcept
    -> frame_arena & {
    return *arena_;
}

#endif
