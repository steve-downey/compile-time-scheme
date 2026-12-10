// src/smd/cl/eval/outcome.hpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_OUTCOME_HPP
#define SRC_SMD_CL_EVAL_OUTCOME_HPP

#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/symbol/symbol_id.hpp>

#include <concepts>
#include <optional>
#include <span>
#include <utility>
#include <variant>

namespace smd::cl::eval {

// 4d13956c-6d19-41bf-b7b2-041b1a4d9b19
/// The most values one form can return: ANSI's least permitted
/// `multiple-values-limit`.
inline constexpr int multiple_values_limit = 20;

/// The values one form returned: none, one, or several.
///
/// Multiple values are not an object. No variable, cons or closure can hold
/// them, so they exist only in a completion on its way to the form that
/// receives it. That is why a fixed bound here is not a capacity in a value's
/// type (decision D14): @ref value is unchanged, and the bound is the
/// language's own limit rather than storage a program configures.
///
/// One value, the common case, is stored without the list, and a list of one
/// is stored as one value, so equal values compare equal however they were
/// made. The primary value is kept as well: it is what a context that wants
/// one value reads, and it is `nil` when there are none.
class multiple_values {
  public:
    /// The values, left to right, when there are not exactly one.
    using list = foundation::static_vector<value, multiple_values_limit>;

    /// Exactly one value, which is a fixnum zero by default.
    constexpr multiple_values() = default;

    /// Exactly the value @p v.
    constexpr multiple_values(value v);

    /// The values @p all; @p nil is the primary value when there are none.
    constexpr multiple_values(list const &all, value nil);

    /// Returns the first value, or `nil` when there are none.
    [[nodiscard]] constexpr auto primary() const -> value const &;

    /// Returns every value, left to right.
    [[nodiscard]] constexpr auto all() const -> std::span<value const>;

    // HIDDEN FRIEND
    friend constexpr auto operator==(multiple_values const &,
                                     multiple_values const &) -> bool = default;

  private:
    value primary_{};
    std::optional<list> several_{};
};
// 4d13956c-6d19-41bf-b7b2-041b1a4d9b19 end

// 8f5b0a1c-3f0e-4f6f-95b0-2a0b4a5f6c31
/// A non-local exit in flight: which exit point it is aimed at, and the
/// values it is carrying there.
///
/// The target carries a name and an activation identity. "Is this unwind aimed
/// at me?" is asked and answered by the frame of a block, catch or tagbody,
/// which is where the question belongs — no evaluator-wide register, and no
/// sentinel.
struct unwind {
    symbol::symbol_id target{}; ///< The block's name; invalid for a throw.
    multiple_values payload{};  ///< The values it carries.
    int activation = -1;        ///< The exit point's activation, or unmatched.

    // HIDDEN FRIEND
    friend constexpr auto operator==(unwind const &, unwind const &)
        -> bool = default;
};

/// How one evaluation completes: with its values, with a diagnosed error, or
/// with an unwind in flight. Decision D13.
///
/// The three are distinct alternatives of one type, so control flow does
/// not travel in the error channel. The closure backends of the pivot
/// multiplexed all of this onto a two-alternative @c result and told the
/// cases apart with a pair of sentinel @c parse_error messages compared by
/// pointer identity — which is why those sentinels had to be named
/// @c inline @c constexpr @c char[] objects rather than bare literals,
/// since equal string literals need not share an address. None of that
/// machinery is ported. There is nothing to discriminate.
///
/// This is the generalisation of what the sender backend already got right
/// (`docs/compiler_architecture.org`, "A sender has three completion
/// channels, and that is a semantic resource"): a value to @c set_value, an
/// error to @c set_error, an unwind to @c set_stopped. What that section
/// warns must be *reconstructed* rather than inherited is
/// `unwind-protect`'s run-the-cleanup-on-every-exit-path property, because
/// with the channels split there is no longer a single merged exit path for
/// one unconditional statement to sit on. In this machine it is
/// reconstructed by a continuation frame that intercepts all three
/// alternatives and funnels them through the same cleanup —
/// see @c detail::k_protect in <smd/cl/eval/machine.hpp>.
class outcome {
  public:
    /// Completes with @p v.
    constexpr outcome(value v);

    /// Completes with the values @p v.
    constexpr outcome(multiple_values v);

    /// Completes with the diagnosed error @p e.
    constexpr outcome(foundation::parse_error e);

    /// Completes with the unwind @p u in flight.
    constexpr outcome(unwind u);

    /// Returns true if this completed with values, however many.
    [[nodiscard]] constexpr auto is_value() const -> bool;

    /// Returns true if this completed with a diagnosed error.
    [[nodiscard]] constexpr auto is_error() const -> bool;

    /// Returns true if this completed with an unwind in flight.
    [[nodiscard]] constexpr auto is_unwind() const -> bool;

    /// Returns the primary value: what a context that wants one value reads.
    /// @pre is_value()
    [[nodiscard]] constexpr auto as_value() const -> value const &;

    /// Returns every value.
    /// @pre is_value()
    [[nodiscard]] constexpr auto as_values() const -> multiple_values const &;

    /// Returns the error.
    /// @pre is_error()
    [[nodiscard]] constexpr auto as_error() const
        -> foundation::parse_error const &;

    /// Returns the unwind.
    /// @pre is_unwind()
    [[nodiscard]] constexpr auto as_unwind() const -> unwind const &;

    // HIDDEN FRIEND
    friend constexpr auto operator==(outcome const &, outcome const &)
        -> bool = default;

  private:
    std::variant<multiple_values, foundation::parse_error, unwind> data_;
};
// 8f5b0a1c-3f0e-4f6f-95b0-2a0b4a5f6c31 end

constexpr multiple_values::multiple_values(value v) : primary_{std::move(v)} {}

constexpr multiple_values::multiple_values(list const &all, value nil)
    : primary_{all.empty() ? std::move(nil) : all[0]},
      several_{all.size() == 1 ? std::nullopt : std::optional<list>{all}} {}

constexpr auto multiple_values::primary() const -> value const & {
    return primary_;
}

constexpr auto multiple_values::all() const -> std::span<value const> {
    if (several_) {
        return std::span<value const>{several_->begin(), several_->end()};
    }
    return std::span<value const>{&primary_, 1};
}

constexpr outcome::outcome(value v) : data_{multiple_values{std::move(v)}} {}

constexpr outcome::outcome(multiple_values v) : data_{std::move(v)} {}

constexpr outcome::outcome(foundation::parse_error e) : data_{e} {}

constexpr outcome::outcome(unwind u) : data_{std::move(u)} {}

constexpr auto outcome::is_value() const -> bool {
    return std::holds_alternative<multiple_values>(data_);
}

constexpr auto outcome::is_error() const -> bool {
    return std::holds_alternative<foundation::parse_error>(data_);
}

constexpr auto outcome::is_unwind() const -> bool {
    return std::holds_alternative<unwind>(data_);
}

constexpr auto outcome::as_value() const -> value const & {
    return std::get<multiple_values>(data_).primary();
}

constexpr auto outcome::as_values() const -> multiple_values const & {
    return std::get<multiple_values>(data_);
}

constexpr auto outcome::as_error() const -> foundation::parse_error const & {
    return std::get<foundation::parse_error>(data_);
}

constexpr auto outcome::as_unwind() const -> unwind const & {
    return std::get<unwind>(data_);
}

/// Widens a two-alternative @ref foundation::result into the three-channel
/// @ref outcome: the value channel or the error channel, never the unwind
/// one.
///
/// This is the direction that is always safe. The other direction is not a
/// function at all, which is the point of the split: an unwind in flight
/// has nowhere to go in a type that has only value and error, and pretending
/// otherwise is what the sentinel messages were for.
///
/// The @c has_value test here is not a D15 ladder but the natural
/// transformation itself, and this is the one place it is written. Widening
/// is not a Monad operation: @c bind stays inside one effect, and the whole
/// content of this function is that it does not. Callers holding a
/// @c result of something already outcome-shaped — @c machine::run, whose
/// answer is the pending outcome rather than the trampoline's step count —
/// get the collapse from @p T being @ref outcome itself.
///
/// @tparam T The result's success type; anything an @ref outcome can be
///           built from, which is @ref value, @ref multiple_values,
///           @ref unwind, or an @ref outcome already.
template <class T>
    requires std::constructible_from<outcome, T const &>
[[nodiscard]] constexpr auto to_outcome(foundation::result<T> const &r)
    -> outcome {
    if (!r.has_value()) {
        return outcome{r.error()};
    }
    return outcome{r.value()};
}

} // namespace smd::cl::eval

#endif
