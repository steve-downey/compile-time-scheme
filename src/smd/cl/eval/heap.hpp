// src/smd/cl/eval/heap.hpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_HEAP_HPP
#define SRC_SMD_CL_EVAL_HEAP_HPP

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/static_vector.hpp>

#include <algorithm>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>
#include <variant>

namespace smd::cl::eval {

/// One cons cell.
struct cons_cell {
    value car{}; ///< The first half.
    value cdr{}; ///< The second half.

    // HIDDEN FRIEND
    friend constexpr auto operator==(cons_cell const &, cons_cell const &)
        -> bool = default;
};

/// A function object: a `core_lambda` node plus the environment it closed
/// over.
///
/// The parameter list is not copied here — it lives in the core tree's
/// @c core_lambda tag, which the machine already holds. A closure is
/// therefore a node index plus its two lexical environments, and the
/// question "what are this function's parameters?" has exactly one answer,
/// in exactly one place.
struct closure {
    int lambda_node = -1; ///< The `core_lambda` node index.
    value env{};          ///< Shared lexical binding locations.
    value blocks{};       ///< Captured lexical block activations.

    // HIDDEN FRIEND
    friend constexpr auto operator==(closure const &, closure const &)
        -> bool = default;
};

/// Storage for every object a running program builds: cons cells, string
/// characters, bignum digits, and closures.
///
/// Allocation is diagnosed, never asserted: a program that is merely too
/// big for the arena gets a @ref foundation::parse_error, the discipline
/// the elaborator's @c add_leaf_checked established. There is no reclaim —
/// this is an arena, and a compile-time evaluation is short.
///
/// The capacities are template parameters because the heap is storage;
/// nothing that flows through a program carries one (decision D14).
///
/// @tparam MaxCells       Maximum cons cells.
/// @tparam MaxStringChars Maximum characters across all string objects.
/// @tparam MaxClosures    Maximum closures.
/// @tparam MaxDigits      Maximum digits across all bignums.
/// @tparam MaxRatios      Maximum distinct ratios.
// 6a2fbb0b-6b7b-4b0e-9cb9-1a25f9f6a3d2
template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits = 64,
          int MaxRatios = 16>
class heap {
  public:
    constexpr heap() = default;

    /// Allocates a cell holding @p car and @p cdr, or diagnoses a full heap.
    [[nodiscard]] constexpr auto cons(value car, value cdr)
        -> foundation::result<value>;

    /// Returns the cell @p ref names.
    /// @pre ref.valid() and ref names a cell of this heap
    [[nodiscard]] constexpr auto cell(cons_ref ref) const -> cons_cell const &;

    /// Replaces the cdr of a cell, including a shared lexical binding pair.
    /// @pre ref.valid() and ref names a cell of this heap
    constexpr auto set_cdr(cons_ref ref, value bound) -> void;

    /// Replaces the car of a cell, such as a list walk's cursor.
    /// @pre ref.valid() and ref names a cell of this heap
    constexpr auto set_car(cons_ref ref, value bound) -> void;

    /// Copies @p text into the string pool as a fresh string, or diagnoses
    /// a full pool.
    ///
    /// A string's identity is its place in the pool, so an empty string
    /// takes one character of the pool that it does not count, and no two
    /// strings share a place.
    [[nodiscard]] constexpr auto make_string(std::string_view text)
        -> foundation::result<value>;

    /// Copies the characters of @p chars into the string pool as a fresh
    /// string, as @ref make_string of a view does. The range is counted
    /// before it is copied, so it is traversed twice; a list's characters
    /// can be read this way without first being measured.
    template <std::ranges::forward_range Chars>
        requires std::convertible_to<std::ranges::range_reference_t<Chars>,
                                     char> &&
                 (!std::convertible_to<Chars const &, std::string_view>)
    [[nodiscard]] constexpr auto make_string(Chars const &chars)
        -> foundation::result<value>;

    /// Returns the characters @p ref names, as a view into this heap.
    [[nodiscard]] constexpr auto string(string_ref ref) const
        -> std::string_view;

    /// Replaces the character at @p index of the string @p ref names.
    ///
    /// A string owns its run of the pool, so the store changes that string
    /// and no other, and the string keeps its length and its identity.
    /// @pre 0 <= index < ref.length, and ref names a string of this heap
    constexpr auto set_char(string_ref ref, int index, char c) -> void;

    /// Returns the characters of the string @p ref names, to change in
    /// place, as FILL, REPLACE, NREVERSE and SORT of a string do.
    ///
    /// The span covers the string's own run of the pool, so a change
    /// through it changes that string and no other, and the string keeps
    /// its length and its identity.
    /// @pre ref names a string of this heap
    [[nodiscard]] constexpr auto characters(string_ref ref) -> std::span<char>;

    /// Makes a fresh vector whose elements are the proper list @p elements,
    /// or diagnoses a full heap.
    ///
    /// The vector takes the list as its own, so the caller passes a list
    /// that nothing else holds. One header cell records the length and
    /// gives the vector its identity.
    [[nodiscard]] constexpr auto make_vector(value elements)
        -> foundation::result<value>;

    /// Returns the number of elements of @p vector.
    /// @pre vector names a vector of this heap
    [[nodiscard]] constexpr auto vector_length(value_vector vector) const
        -> int;

    /// Returns the list of the elements of @p vector, which belongs to the
    /// vector: a caller that hands it on copies it first.
    /// @pre vector names a vector of this heap
    [[nodiscard]] constexpr auto vector_contents(value_vector vector) const
        -> value const &;

    /// Makes the proper list @p elements the elements of @p vector, which
    /// keeps its header cell and so its identity, as NREVERSE of a vector
    /// does after relinking the vector's own list.
    /// @pre elements has the vector's length, and nothing else holds it
    constexpr auto set_vector_contents(value_vector vector, value elements)
        -> void;

    /// Returns the bignum whose sign is @p negative and whose magnitude has
    /// the digits @p magnitude, least significant first, or diagnoses a
    /// full digit pool.
    ///
    /// Bignums are interned: the handle names the first run of the pool
    /// that holds these digits, appending them only if no run does. A run
    /// found later is never earlier than one found now, because the pool
    /// only grows at its end, so every bignum with one value has one
    /// handle, and comparing handles compares values. Digits are never
    /// reclaimed, as characters are not, but a value is stored once however
    /// often it is computed.
    /// @pre magnitude is trimmed, and is outside the fixnum range with
    ///      the sign @p negative
    [[nodiscard]] constexpr auto
    make_bignum(bool negative, std::span<bignum_digit const> magnitude)
        -> foundation::result<value>;

    /// Returns the digits of the bignum @p ref names, least significant
    /// first.
    /// @pre ref names a bignum of this heap
    [[nodiscard]] constexpr auto bignum_digits(bignum_ref ref) const
        -> std::span<bignum_digit const>;

    /// Returns how many digits the bignum pool holds in all, which bounds
    /// the size of any one bignum, so that an operation can refuse a result
    /// too large to keep before it computes one.
    [[nodiscard]] static constexpr auto digit_capacity() -> int {
        return MaxDigits;
    }

    /// Returns how many characters the string pool holds in all, which
    /// bounds the length of any one string, so that the printer can stop
    /// writing text too long to keep.
    [[nodiscard]] static constexpr auto string_capacity() -> int {
        return MaxStringChars;
    }

    /// Returns the ratio @p numerator / @p denominator: the ratio this heap
    /// already holds with that value, or a new one in a cell of its own.
    /// Diagnoses a full heap or a full ratio pool.
    /// @pre the two are integers of this heap in lowest terms, and the
    ///      denominator is greater than one
    [[nodiscard]] constexpr auto make_ratio(value numerator, value denominator)
        -> foundation::result<value>;

    /// Returns the cell that holds the numerator, its car, and the
    /// denominator, its cdr, of the ratio @p ratio.
    /// @pre ratio names a ratio of this heap
    [[nodiscard]] constexpr auto ratio_parts(value_ratio ratio) const
        -> cons_cell const &;

    /// Allocates a closure over @p lambda_node capturing @p env and @p blocks,
    /// or diagnoses a full heap.
    [[nodiscard]] constexpr auto make_closure(int lambda_node, value env,
                                              value blocks = {})
        -> foundation::result<closure_ref>;

    /// Returns the closure @p ref names.
    /// @pre ref.valid() and ref names a closure of this heap
    [[nodiscard]] constexpr auto closure_at(closure_ref ref) const
        -> closure const &;

    /// A forward range over the elements of a proper list.
    ///
    /// Iteration stops at the first non-cons tail, so a dotted list yields
    /// its elements and drops its tail, and anything that is not a cons is
    /// an empty range — including `nil`, which is how "the empty list has
    /// no elements" falls out rather than being special-cased. This is the
    /// evaluator's only way to walk a chain: a chain walk written by hand
    /// would be a raw loop, and here the loop is the iterator's increment.
    class list_view;

    /// Returns the elements of the list @p head.
    [[nodiscard]] constexpr auto list(value const &head) const -> list_view;

  private:
    foundation::static_vector<cons_cell, MaxCells> cells_{};
    foundation::static_vector<char, MaxStringChars> chars_{};
    foundation::static_vector<bignum_digit, MaxDigits> digits_{};
    foundation::static_vector<cons_ref, MaxRatios> ratios_{};
    foundation::static_vector<closure, MaxClosures> closures_{};
};
// 6a2fbb0b-6b7b-4b0e-9cb9-1a25f9f6a3d2 end

/// Returns the cell handle @p v names, or the invalid handle if @p v is not
/// a cons.
[[nodiscard]] constexpr auto as_cons(value const &v) -> cons_ref {
    auto const *pair = std::get_if<value_cons>(&v);
    return pair != nullptr ? pair->ref : cons_ref{};
}

// b5e6c9e7-7f4e-4a52-8a3a-2f1d0c7a4b90
template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
class heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits,
           MaxRatios>::list_view
    : public std::ranges::view_interface<list_view> {
  public:
    /// Walks the chain one cell at a time.
    class iterator {
      public:
        using iterator_concept = std::forward_iterator_tag;
        using iterator_category = std::forward_iterator_tag;
        using value_type = value;
        using difference_type = std::ptrdiff_t;

        constexpr iterator() = default;

        /// Positions this iterator at the cell @p at of @p owner.
        constexpr iterator(heap const *owner, cons_ref at)
            : heap_{owner}, at_{at} {}

        [[nodiscard]] constexpr auto operator*() const -> value const & {
            return heap_->cell(at_).car;
        }

        constexpr auto operator++() -> iterator & {
            at_ = as_cons(heap_->cell(at_).cdr);
            return *this;
        }

        constexpr auto operator++(int) -> iterator {
            iterator const before = *this;
            ++*this;
            return before;
        }

        // HIDDEN FRIEND
        friend constexpr auto operator==(iterator const &, iterator const &)
            -> bool = default;

        // HIDDEN FRIEND
        friend constexpr auto operator==(iterator const &it,
                                         std::default_sentinel_t) -> bool {
            return !it.at_.valid();
        }

      private:
        heap const *heap_ = nullptr;
        cons_ref at_{};
    };

    constexpr list_view() = default;

    /// Views the list starting at @p at in @p owner.
    constexpr list_view(heap const *owner, cons_ref at) : first_{owner, at} {}

    [[nodiscard]] constexpr auto begin() const -> iterator { return first_; }

    [[nodiscard]] constexpr auto end() const -> std::default_sentinel_t {
        return std::default_sentinel;
    }

  private:
    iterator first_{};
};
// b5e6c9e7-7f4e-4a52-8a3a-2f1d0c7a4b90 end

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::cons(
    value car, value cdr) -> foundation::result<value> {
    if (cells_.size() >= cells_.capacity()) {
        return foundation::parse_error{{}, "heap is full"};
    }
    cells_.push_back(cons_cell{std::move(car), std::move(cdr)});
    return value{value_cons{cons_ref{cells_.size() - 1}}};
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::cell(
    cons_ref ref) const -> cons_cell const & {
    assert(ref.valid() && ref.index < cells_.size());
    return cells_[ref.index];
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::set_cdr(
    cons_ref ref, value bound) -> void {
    assert(ref.valid() && ref.index < cells_.size());
    cells_[ref.index].cdr = std::move(bound);
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::set_car(
    cons_ref ref, value bound) -> void {
    assert(ref.valid() && ref.index < cells_.size());
    cells_[ref.index].car = std::move(bound);
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::make_string(
    std::string_view text) -> foundation::result<value> {
    return make_string(std::ranges::subrange(text.begin(), text.end()));
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
template <std::ranges::forward_range Chars>
    requires std::convertible_to<std::ranges::range_reference_t<Chars>, char> &&
             (!std::convertible_to<Chars const &, std::string_view>)
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::make_string(
    Chars const &text) -> foundation::result<value> {
    int const length = static_cast<int>(std::ranges::distance(text));
    if (chars_.size() + std::max(length, 1) > chars_.capacity()) {
        return foundation::parse_error{{}, "string storage is full"};
    }
    string_ref const ref{chars_.size(), length};
    std::ranges::for_each(text, [this](char c) { chars_.push_back(c); });
    if (length == 0) {
        chars_.push_back('\0');
    }
    return value{value_string{ref}};
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::string(
    string_ref ref) const -> std::string_view {
    return std::string_view{chars_.begin() + ref.offset,
                            static_cast<std::size_t>(ref.length)};
}

// 72b9271c-0092-4d72-80d0-5ea54d76a317
template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::set_char(
    string_ref ref, int index, char c) -> void {
    assert(index >= 0 && index < ref.length &&
           ref.offset + ref.length <= chars_.size());
    chars_[ref.offset + index] = c;
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::characters(
    string_ref ref) -> std::span<char> {
    assert(ref.offset + ref.length <= chars_.size());
    return std::span<char>{chars_.begin() + ref.offset,
                           static_cast<std::size_t>(ref.length)};
}
// 72b9271c-0092-4d72-80d0-5ea54d76a317 end

// 06633b1c-9134-489b-b099-e87ca33d30d3
template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::make_vector(
    value elements) -> foundation::result<value> {
    int const length = static_cast<int>(std::ranges::distance(list(elements)));
    auto header = cons(value{value_fixnum{length}}, std::move(elements));
    if (!header.has_value()) {
        return header;
    }
    return value{value_vector{as_cons(header.value())}};
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits,
                    MaxRatios>::vector_length(value_vector vector) const
    -> int {
    return std::get<value_fixnum>(cell(vector.cell).car).value;
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits,
                    MaxRatios>::vector_contents(value_vector vector) const
    -> value const & {
    return cell(vector.cell).cdr;
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits,
                    MaxRatios>::set_vector_contents(value_vector vector,
                                                    value elements) -> void {
    set_cdr(vector.cell, std::move(elements));
}
// 06633b1c-9134-489b-b099-e87ca33d30d3 end

// 7275ce28-d649-4f0b-9f5c-c084d6ba6b38
template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::make_bignum(
    bool negative, std::span<bignum_digit const> magnitude)
    -> foundation::result<value> {
    assert(!magnitude.empty() && magnitude.back() != 0);
    auto found = std::ranges::search(digits_, magnitude);
    if (found.empty()) {
        if (digits_.size() + std::ssize(magnitude) > digits_.capacity()) {
            return foundation::parse_error{{}, "bignum storage is full"};
        }
        digits_.append_range(magnitude);
        // The appended digits are one run that holds them, but an earlier
        // run may now hold them too, starting before the append and ending
        // in it; the handle names the first.
        found = std::ranges::search(digits_, magnitude);
    }
    int const length = static_cast<int>(magnitude.size());
    return value{value_bignum{
        bignum_ref{static_cast<int>(found.begin() - digits_.begin()),
                   negative ? -length : length}}};
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits,
                    MaxRatios>::bignum_digits(bignum_ref ref) const
    -> std::span<bignum_digit const> {
    assert(ref.offset + ref.length() <= digits_.size());
    return std::span<bignum_digit const>{
        digits_.begin() + ref.offset, static_cast<std::size_t>(ref.length())};
}
// 7275ce28-d649-4f0b-9f5c-c084d6ba6b38 end

// 45139e57-0d96-4334-b48d-167721ac2c9c
template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::make_ratio(
    value numerator, value denominator) -> foundation::result<value> {
    // Integers have one representation each, so two ratios with one value
    // have equal parts, and the search finds the ratio that already has it.
    auto const held = std::ranges::find_if(ratios_, [&](cons_ref ref) {
        return cell(ref).car == numerator && cell(ref).cdr == denominator;
    });
    if (held != ratios_.end()) {
        return value{value_ratio{*held}};
    }
    if (ratios_.size() >= ratios_.capacity()) {
        return foundation::parse_error{{}, "ratio storage is full"};
    }
    auto const made = cons(std::move(numerator), std::move(denominator));
    if (!made.has_value()) {
        return made;
    }
    cons_ref const holding = as_cons(made.value());
    ratios_.push_back(holding);
    return value{value_ratio{holding}};
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::ratio_parts(
    value_ratio ratio) const -> cons_cell const & {
    return cell(ratio.cell);
}
// 45139e57-0d96-4334-b48d-167721ac2c9c end

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::make_closure(
    int lambda_node, value env, value blocks)
    -> foundation::result<closure_ref> {
    if (closures_.size() >= closures_.capacity()) {
        return foundation::parse_error{{}, "too many closures"};
    }
    closures_.push_back(
        closure{lambda_node, std::move(env), std::move(blocks)});
    return closure_ref{closures_.size() - 1};
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::closure_at(
    closure_ref ref) const -> closure const & {
    assert(ref.valid() && ref.index < closures_.size());
    return closures_[ref.index];
}

template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits,
          int MaxRatios>
constexpr auto
heap<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>::list(
    value const &head) const -> list_view {
    return list_view{this, as_cons(head)};
}

} // namespace smd::cl::eval

#endif
