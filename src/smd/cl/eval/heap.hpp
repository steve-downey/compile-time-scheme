// src/smd/cl/eval/heap.hpp                                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_EVAL_HEAP_HPP
#define SRC_SMD_CL_EVAL_HEAP_HPP

#include <smd/cl/eval/bignum.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/kit/foundation/segmented_vector.hpp>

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
/// What the heap keeps its objects in is a policy, @p Pools, because the
/// heap is storage; nothing that flows through a program carries a
/// capacity (decision D14). @ref fixed_pools gives each kind of object a
/// capacity that is part of the heap's type, and the heap is then usable
/// as a constant. @ref growing_pools allocates as a program needs, and a
/// heap of them is full only when memory is.
///
/// Either way an object never moves: a reference or a view this heap
/// returns stays good while the heap does, whatever is allocated after.
///
/// @tparam Pools The five containers, as @ref fixed_pools names them.
// 6a2fbb0b-6b7b-4b0e-9cb9-1a25f9f6a3d2
template <class Pools>
class basic_heap {
    template <class>
    friend class basic_heap;

  public:
    constexpr basic_heap() = default;

    /// Makes a heap that holds what @p other holds, each object under the
    /// handle it has there, so that a value of @p other is a value of this
    /// heap.
    template <class Other>
        requires(!std::same_as<Other, Pools>) &&
                std::constructible_from<typename Pools::cells,
                                        std::from_range_t,
                                        typename Other::cells const &>
    constexpr explicit basic_heap(basic_heap<Other> const &other);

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
        return Pools::digit_capacity;
    }

    /// Returns how many characters the string pool holds in all, which
    /// bounds the length of any one string, so that the printer can stop
    /// writing text too long to keep.
    [[nodiscard]] static constexpr auto string_capacity() -> int {
        return Pools::string_capacity;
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
    typename Pools::cells cells_{};
    typename Pools::chars chars_{};
    typename Pools::digits digits_{};
    typename Pools::ratios ratios_{};
    typename Pools::closures closures_{};
};

/// Pools with a capacity each, kept inside the heap.
///
/// @tparam MaxCells       Maximum cons cells.
/// @tparam MaxStringChars Maximum characters across all string objects.
/// @tparam MaxClosures    Maximum closures.
/// @tparam MaxDigits      Maximum digits across all bignums.
/// @tparam MaxRatios      Maximum distinct ratios.
template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits = 64,
          int MaxRatios = 16>
struct fixed_pools {
    using cells = foundation::static_vector<cons_cell, MaxCells>;
    using chars = foundation::static_vector<char, MaxStringChars>;
    using digits = foundation::static_vector<bignum_digit, MaxDigits>;
    using ratios = foundation::static_vector<cons_ref, MaxRatios>;
    using closures = foundation::static_vector<closure, MaxClosures>;

    /// The most digits one bignum may have: all the pool holds.
    static constexpr int digit_capacity = MaxDigits;
    /// The most characters one string may have: all the pool holds.
    static constexpr int string_capacity = MaxStringChars;
};

/// Pools that allocate as a program needs and reclaim nothing.
struct growing_pools {
    using cells = kit::foundation::segmented_vector<cons_cell>;
    using chars = kit::foundation::segmented_vector<char>;
    using digits = kit::foundation::segmented_vector<bignum_digit>;
    using ratios = kit::foundation::segmented_vector<cons_ref>;
    using closures = kit::foundation::segmented_vector<closure>;

    /// The most digits one bignum may have, which is two million bits.
    static constexpr int digit_capacity = 1 << 16;
    /// The most characters one string may have.
    static constexpr int string_capacity = 1 << 24;
};

/// A heap of fixed capacities, which is what a constant holds.
template <int MaxCells, int MaxStringChars, int MaxClosures, int MaxDigits = 64,
          int MaxRatios = 16>
using heap = basic_heap<
    fixed_pools<MaxCells, MaxStringChars, MaxClosures, MaxDigits, MaxRatios>>;

/// A heap that grows as a program needs.
using growing_heap = basic_heap<growing_pools>;

namespace detail {

/// Returns true if @p pool has room for @p count more elements in one
/// contiguous run.
template <class T, int Capacity>
[[nodiscard]] constexpr auto
make_room(foundation::static_vector<T, Capacity> &pool, int count) -> bool;

/// Makes room in @p pool for @p count more elements in one contiguous run,
/// and returns true, or returns false if the pool's indexes cannot number
/// them.
template <class T>
[[nodiscard]] constexpr auto
make_room(kit::foundation::segmented_vector<T> &pool, int count) -> bool;

/// Returns the index in @p pool of the first contiguous run equal to
/// @p run, or -1 if there is none.
template <class T, int Capacity>
[[nodiscard]] constexpr auto
find_run(foundation::static_vector<T, Capacity> const &pool,
         std::span<T const> run) -> int;

/// Returns the index in @p pool of the first contiguous run equal to
/// @p run, or -1 if there is none.
template <class T>
[[nodiscard]] constexpr auto
find_run(kit::foundation::segmented_vector<T> const &pool,
         std::span<T const> run) -> int;

/// Returns the address of the element at @p offset of @p pool, from which
/// a run that was given room is contiguous. An offset at the pool's end is
/// the address of an empty run.
template <class Pool>
[[nodiscard]] constexpr auto address(Pool &pool, int offset)
    -> decltype(&pool[0]);

template <class T, int Capacity>
constexpr auto make_room(foundation::static_vector<T, Capacity> &pool,
                         int count) -> bool {
    return pool.size() + count <= pool.capacity();
}

template <class T>
constexpr auto make_room(kit::foundation::segmented_vector<T> &pool, int count)
    -> bool {
    if (!pool.has_contiguous_room(count)) {
        return false;
    }
    pool.reserve_contiguous(count);
    return true;
}

template <class T, int Capacity>
constexpr auto find_run(foundation::static_vector<T, Capacity> const &pool,
                        std::span<T const> run) -> int {
    auto const found = std::ranges::search(pool, run);
    return found.empty() ? -1 : static_cast<int>(found.begin() - pool.begin());
}

template <class T>
constexpr auto find_run(kit::foundation::segmented_vector<T> const &pool,
                        std::span<T const> run) -> int {
    return pool.find_run(run);
}

template <class Pool>
constexpr auto address(Pool &pool, int offset) -> decltype(&pool[0]) {
    return offset < pool.size() ? &pool[offset] : nullptr;
}

} // namespace detail
// 6a2fbb0b-6b7b-4b0e-9cb9-1a25f9f6a3d2 end

/// Returns the cell handle @p v names, or the invalid handle if @p v is not
/// a cons.
[[nodiscard]] constexpr auto as_cons(value const &v) -> cons_ref {
    auto const *pair = std::get_if<value_cons>(&v);
    return pair != nullptr ? pair->ref : cons_ref{};
}

// b5e6c9e7-7f4e-4a52-8a3a-2f1d0c7a4b90
template <class Pools>
class basic_heap<Pools>::list_view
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
        constexpr iterator(basic_heap const *owner, cons_ref at)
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
        basic_heap const *heap_ = nullptr;
        cons_ref at_{};
    };

    constexpr list_view() = default;

    /// Views the list starting at @p at in @p owner.
    constexpr list_view(basic_heap const *owner, cons_ref at)
        : first_{owner, at} {}

    [[nodiscard]] constexpr auto begin() const -> iterator { return first_; }

    [[nodiscard]] constexpr auto end() const -> std::default_sentinel_t {
        return std::default_sentinel;
    }

  private:
    iterator first_{};
};
// b5e6c9e7-7f4e-4a52-8a3a-2f1d0c7a4b90 end

template <class Pools>
template <class Other>
    requires(!std::same_as<Other, Pools>) &&
                std::constructible_from<typename Pools::cells,
                                        std::from_range_t,
                                        typename Other::cells const &>
constexpr basic_heap<Pools>::basic_heap(basic_heap<Other> const &other)
    : cells_{std::from_range, other.cells_},
      chars_{std::from_range, other.chars_},
      digits_{std::from_range, other.digits_},
      ratios_{std::from_range, other.ratios_},
      closures_{std::from_range, other.closures_} {}

template <class Pools>
constexpr auto basic_heap<Pools>::cons(value car, value cdr)
    -> foundation::result<value> {
    if (cells_.size() >= cells_.capacity()) {
        return foundation::parse_error{{}, "heap is full"};
    }
    cells_.push_back(cons_cell{std::move(car), std::move(cdr)});
    return value{value_cons{cons_ref{cells_.size() - 1}}};
}

template <class Pools>
constexpr auto basic_heap<Pools>::cell(cons_ref ref) const
    -> cons_cell const & {
    assert(ref.valid() && ref.index < cells_.size());
    return cells_[ref.index];
}

template <class Pools>
constexpr auto basic_heap<Pools>::set_cdr(cons_ref ref, value bound) -> void {
    assert(ref.valid() && ref.index < cells_.size());
    cells_[ref.index].cdr = std::move(bound);
}

template <class Pools>
constexpr auto basic_heap<Pools>::set_car(cons_ref ref, value bound) -> void {
    assert(ref.valid() && ref.index < cells_.size());
    cells_[ref.index].car = std::move(bound);
}

template <class Pools>
constexpr auto basic_heap<Pools>::make_string(std::string_view text)
    -> foundation::result<value> {
    return make_string(std::ranges::subrange(text.begin(), text.end()));
}

template <class Pools>
template <std::ranges::forward_range Chars>
    requires std::convertible_to<std::ranges::range_reference_t<Chars>, char> &&
             (!std::convertible_to<Chars const &, std::string_view>)
constexpr auto basic_heap<Pools>::make_string(Chars const &text)
    -> foundation::result<value> {
    int const length = static_cast<int>(std::ranges::distance(text));
    if (length > string_capacity() ||
        !detail::make_room(chars_, std::max(length, 1))) {
        return foundation::parse_error{{}, "string storage is full"};
    }
    string_ref const ref{chars_.size(), length};
    std::ranges::for_each(text, [this](char c) { chars_.push_back(c); });
    if (length == 0) {
        chars_.push_back('\0');
    }
    return value{value_string{ref}};
}

template <class Pools>
constexpr auto basic_heap<Pools>::string(string_ref ref) const
    -> std::string_view {
    return std::string_view{detail::address(chars_, ref.offset),
                            static_cast<std::size_t>(ref.length)};
}

// 72b9271c-0092-4d72-80d0-5ea54d76a317
template <class Pools>
constexpr auto basic_heap<Pools>::set_char(string_ref ref, int index, char c)
    -> void {
    assert(index >= 0 && index < ref.length &&
           ref.offset + ref.length <= chars_.size());
    chars_[ref.offset + index] = c;
}

template <class Pools>
constexpr auto basic_heap<Pools>::characters(string_ref ref)
    -> std::span<char> {
    assert(ref.offset + ref.length <= chars_.size());
    return std::span<char>{detail::address(chars_, ref.offset),
                           static_cast<std::size_t>(ref.length)};
}
// 72b9271c-0092-4d72-80d0-5ea54d76a317 end

// 06633b1c-9134-489b-b099-e87ca33d30d3
template <class Pools>
constexpr auto basic_heap<Pools>::make_vector(value elements)
    -> foundation::result<value> {
    int const length = static_cast<int>(std::ranges::distance(list(elements)));
    auto header = cons(value{value_fixnum{length}}, std::move(elements));
    if (!header.has_value()) {
        return header;
    }
    return value{value_vector{as_cons(header.value())}};
}

template <class Pools>
constexpr auto basic_heap<Pools>::vector_length(value_vector vector) const
    -> int {
    return std::get<value_fixnum>(cell(vector.cell).car).value;
}

template <class Pools>
constexpr auto basic_heap<Pools>::vector_contents(value_vector vector) const
    -> value const & {
    return cell(vector.cell).cdr;
}

template <class Pools>
constexpr auto basic_heap<Pools>::set_vector_contents(value_vector vector,
                                                      value elements) -> void {
    set_cdr(vector.cell, std::move(elements));
}
// 06633b1c-9134-489b-b099-e87ca33d30d3 end

// 7275ce28-d649-4f0b-9f5c-c084d6ba6b38
template <class Pools>
constexpr auto
basic_heap<Pools>::make_bignum(bool negative,
                               std::span<bignum_digit const> magnitude)
    -> foundation::result<value> {
    assert(!magnitude.empty() && magnitude.back() != 0);
    int const length = static_cast<int>(magnitude.size());
    auto found = detail::find_run(digits_, magnitude);
    if (found < 0) {
        if (length > digit_capacity() || !detail::make_room(digits_, length)) {
            return foundation::parse_error{{}, "bignum storage is full"};
        }
        digits_.append_range(magnitude);
        // The appended digits are one run that holds them, but an earlier
        // run may now hold them too, starting before the append and ending
        // in it; the handle names the first.
        found = detail::find_run(digits_, magnitude);
    }
    return value{value_bignum{bignum_ref{found, negative ? -length : length}}};
}

template <class Pools>
constexpr auto basic_heap<Pools>::bignum_digits(bignum_ref ref) const
    -> std::span<bignum_digit const> {
    assert(ref.offset + ref.length() <= digits_.size());
    return std::span<bignum_digit const>{
        detail::address(digits_, ref.offset),
        static_cast<std::size_t>(ref.length())};
}
// 7275ce28-d649-4f0b-9f5c-c084d6ba6b38 end

// 45139e57-0d96-4334-b48d-167721ac2c9c
template <class Pools>
constexpr auto basic_heap<Pools>::make_ratio(value numerator, value denominator)
    -> foundation::result<value> {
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

template <class Pools>
constexpr auto basic_heap<Pools>::ratio_parts(value_ratio ratio) const
    -> cons_cell const & {
    return cell(ratio.cell);
}
// 45139e57-0d96-4334-b48d-167721ac2c9c end

template <class Pools>
constexpr auto basic_heap<Pools>::make_closure(int lambda_node, value env,
                                               value blocks)
    -> foundation::result<closure_ref> {
    if (closures_.size() >= closures_.capacity()) {
        return foundation::parse_error{{}, "too many closures"};
    }
    closures_.push_back(
        closure{lambda_node, std::move(env), std::move(blocks)});
    return closure_ref{closures_.size() - 1};
}

template <class Pools>
constexpr auto basic_heap<Pools>::closure_at(closure_ref ref) const
    -> closure const & {
    assert(ref.valid() && ref.index < closures_.size());
    return closures_[ref.index];
}

template <class Pools>
constexpr auto basic_heap<Pools>::list(value const &head) const -> list_view {
    return list_view{this, as_cons(head)};
}

} // namespace smd::cl::eval

#endif
