// src/smd/kit/foundation/segmented_vector.hpp                       -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_KIT_FOUNDATION_SEGMENTED_VECTOR_HPP
#define SRC_SMD_KIT_FOUNDATION_SEGMENTED_VECTOR_HPP

#include <algorithm>
#include <bit>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <limits>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace smd::kit::foundation {

// 40d339c4-518a-4fa7-bfae-e52a28c29635
/// A vector that grows without moving its elements.
///
/// The elements are kept in blocks. The first block holds a number of
/// elements fixed when the vector is made, the second holds as many again,
/// and each later block holds as many as all the blocks before it. A block
/// is allocated whole and never resized, so a reference to an element
/// stays good for as long as the vector does, whatever is appended after
/// it. That is what @ref static_vector gives a caller and @c std::vector
/// does not.
///
/// An element is found from its index by arithmetic, with no search.
///
/// The elements of one block are contiguous, and a run of elements that
/// must be contiguous is given room in one block by
/// @ref reserve_contiguous.
///
/// @tparam T Element type; it is default-constructible.
template <std::default_initializable T>
class segmented_vector {
    template <bool Const>
    class cursor;

  public:
    /// The element type, named for element-generic code.
    using value_type = T;
    /// An iterator over the elements, in index order.
    using iterator = cursor<false>;
    /// An iterator over the elements as constants, in index order.
    using const_iterator = cursor<true>;

    /// How many elements the first block holds when nothing says.
    static constexpr int default_first_block = 1024;

    /// Makes an empty vector whose first block holds
    /// @ref default_first_block elements.
    constexpr segmented_vector() = default;

    /// Makes an empty vector whose first block holds @p first_block
    /// elements.
    /// @pre first_block > 0
    constexpr explicit segmented_vector(int first_block);

    /// Makes a vector of the elements of @p range, in order, all of them
    /// in the first block, so that they are contiguous and each is at the
    /// index it has in @p range.
    template <std::ranges::forward_range R>
        requires std::convertible_to<std::ranges::range_reference_t<R>, T>
    constexpr segmented_vector(std::from_range_t, R &&range);

    constexpr segmented_vector(segmented_vector const &) = default;
    constexpr auto operator=(segmented_vector const &)
        -> segmented_vector & = default;

    /// Takes the elements of @p other, which is left empty.
    constexpr segmented_vector(segmented_vector &&other) noexcept;
    /// Takes the elements of @p other, which is left empty.
    constexpr auto operator=(segmented_vector &&other) noexcept
        -> segmented_vector &;

    constexpr ~segmented_vector() = default;

    /// Appends @p value to the end.
    constexpr auto push_back(T value) -> void;

    /// Appends the elements of @p range, in order. They are contiguous
    /// only if @ref reserve_contiguous made room for them first.
    template <std::ranges::input_range R>
        requires std::convertible_to<std::ranges::range_reference_t<R>, T>
    constexpr auto append_range(R &&range) -> void;

    /// Removes the last element.
    /// @pre !empty()
    constexpr auto pop_back() -> void;

    /// Makes the next @p count elements appended contiguous.
    ///
    /// If the block the next element would go in has no room for @p count
    /// of them, the rest of it is filled with value-initialized elements,
    /// and so is each later block too small for them. The size grows by
    /// what was filled.
    /// @pre has_contiguous_room(count)
    constexpr auto reserve_contiguous(int count) -> void;

    /// Returns true if @p count more elements can be appended as one
    /// contiguous run, counting what @ref reserve_contiguous would fill to
    /// reach a block that holds them, without passing @ref capacity.
    /// @pre 0 <= count
    [[nodiscard]] constexpr auto has_contiguous_room(int count) const -> bool;

    /// Returns the current number of elements.
    [[nodiscard]] constexpr auto size() const -> int;

    /// Returns the most elements the vector can come to hold, which is
    /// what its indexes can number and not what storage there is.
    [[nodiscard]] constexpr auto capacity() const -> int;

    /// Returns true if the vector contains no elements.
    [[nodiscard]] constexpr auto empty() const -> bool;

    /// Returns a reference to the element at @p index.
    /// @pre 0 <= index < size()
    [[nodiscard]] constexpr auto operator[](int index) -> T &;

    /// Returns a const reference to the element at @p index.
    /// @pre 0 <= index < size()
    [[nodiscard]] constexpr auto operator[](int index) const -> T const &;

    /// Returns the index of the first contiguous run of elements equal to
    /// @p needle, or -1 if there is none. A run that is split between two
    /// blocks is not contiguous and is not found.
    /// @pre @p needle is not empty
    template <std::ranges::forward_range R>
    [[nodiscard]] constexpr auto find_run(R const &needle) const -> int;

    [[nodiscard]] constexpr auto begin() -> iterator;
    [[nodiscard]] constexpr auto begin() const -> const_iterator;
    [[nodiscard]] constexpr auto end() -> iterator;
    [[nodiscard]] constexpr auto end() const -> const_iterator;

    // HIDDEN FRIEND
    friend constexpr auto operator==(segmented_vector const &lhs,
                                     segmented_vector const &rhs) -> bool {
        return std::ranges::equal(lhs, rhs);
    }

  private:
    /// Where an element is: its block, and its place in that block.
    struct place {
        int block = 0;
        int offset = 0;
    };

    /// Returns where the element at @p index is, or would be.
    [[nodiscard]] constexpr auto place_of(int index) const -> place;
    /// Returns how many elements block @p block holds.
    [[nodiscard]] constexpr auto block_size(int block) const -> int;
    /// Returns the index of the first element of block @p block.
    [[nodiscard]] constexpr auto block_start(int block) const -> int;
    /// Returns how many blocks hold an element.
    [[nodiscard]] constexpr auto used_blocks() const -> int;
    /// Returns the elements block @p block holds, which are contiguous.
    /// @pre 0 <= block < used_blocks()
    [[nodiscard]] constexpr auto run(int block) const -> std::span<T const>;
    /// Allocates blocks until there is one for the element at @p index.
    constexpr auto allocate_through(int index) -> void;

    std::vector<std::vector<T>> blocks_{};
    int first_block_ = default_first_block;
    int size_ = 0;
};

/// An iterator over a @ref segmented_vector, which holds the vector and an
/// index and so stays good when the vector grows.
template <std::default_initializable T>
template <bool Const>
class segmented_vector<T>::cursor {
    using owner_type =
        std::conditional_t<Const, segmented_vector const, segmented_vector>;

  public:
    using value_type = T;
    using difference_type = std::ptrdiff_t;
    using reference = std::conditional_t<Const, T const &, T &>;

    constexpr cursor() = default;
    constexpr cursor(owner_type *owner, int index);

    [[nodiscard]] constexpr auto operator*() const -> reference;
    constexpr auto operator++() -> cursor &;
    constexpr auto operator++(int) -> cursor;
    constexpr auto operator--() -> cursor &;
    constexpr auto operator--(int) -> cursor;

    // HIDDEN FRIEND
    friend constexpr auto operator==(cursor const &lhs, cursor const &rhs)
        -> bool {
        return lhs.index_ == rhs.index_;
    }

  private:
    owner_type *owner_ = nullptr;
    int index_ = 0;
};

template <std::default_initializable T>
template <bool Const>
constexpr segmented_vector<T>::cursor<Const>::cursor(owner_type *owner,
                                                     int index)
    : owner_{owner}, index_{index} {}

template <std::default_initializable T>
template <bool Const>
constexpr auto segmented_vector<T>::cursor<Const>::operator*() const
    -> reference {
    return (*owner_)[index_];
}

template <std::default_initializable T>
template <bool Const>
constexpr auto segmented_vector<T>::cursor<Const>::operator++() -> cursor & {
    ++index_;
    return *this;
}

template <std::default_initializable T>
template <bool Const>
constexpr auto segmented_vector<T>::cursor<Const>::operator++(int) -> cursor {
    auto const before = *this;
    ++index_;
    return before;
}

template <std::default_initializable T>
template <bool Const>
constexpr auto segmented_vector<T>::cursor<Const>::operator--() -> cursor & {
    --index_;
    return *this;
}

template <std::default_initializable T>
template <bool Const>
constexpr auto segmented_vector<T>::cursor<Const>::operator--(int) -> cursor {
    auto const before = *this;
    --index_;
    return before;
}

template <std::default_initializable T>
constexpr segmented_vector<T>::segmented_vector(int first_block)
    : first_block_{first_block} {
    assert(first_block > 0);
}

template <std::default_initializable T>
template <std::ranges::forward_range R>
    requires std::convertible_to<std::ranges::range_reference_t<R>, T>
constexpr segmented_vector<T>::segmented_vector(std::from_range_t, R &&range)
    : first_block_{std::max(default_first_block,
                            static_cast<int>(std::ranges::distance(range)))} {
    append_range(std::forward<R>(range));
}

template <std::default_initializable T>
constexpr segmented_vector<T>::segmented_vector(
    segmented_vector &&other) noexcept
    : blocks_{std::exchange(other.blocks_, {})},
      first_block_{other.first_block_}, size_{std::exchange(other.size_, 0)} {}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::operator=(segmented_vector &&other) noexcept
    -> segmented_vector & {
    blocks_ = std::exchange(other.blocks_, {});
    first_block_ = other.first_block_;
    size_ = std::exchange(other.size_, 0);
    return *this;
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::push_back(T value) -> void {
    assert(size_ < capacity());
    allocate_through(size_);
    auto const at = place_of(size_);
    blocks_[static_cast<std::size_t>(at.block)]
           [static_cast<std::size_t>(at.offset)] = std::move(value);
    ++size_;
}

template <std::default_initializable T>
template <std::ranges::input_range R>
    requires std::convertible_to<std::ranges::range_reference_t<R>, T>
constexpr auto segmented_vector<T>::append_range(R &&range) -> void {
    // substrate generic algorithm: implements append_range
    for (auto &&element : range) {
        push_back(std::forward<decltype(element)>(element));
    }
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::pop_back() -> void {
    assert(size_ > 0);
    --size_;
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::reserve_contiguous(int count) -> void {
    assert(has_contiguous_room(count));
    // substrate generic algorithm: cursor scan for the first block from
    // here with room, filling what is passed over.
    for (auto at = place_of(size_); block_size(at.block) - at.offset < count;
         at = place_of(size_)) {
        auto const skipped = block_start(at.block + 1) - size_;
        allocate_through(size_);
        std::ranges::fill(
            std::span{blocks_[static_cast<std::size_t>(at.block)]}.subspan(
                static_cast<std::size_t>(at.offset)),
            T{});
        size_ += skipped;
    }
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::has_contiguous_room(int count) const
    -> bool {
    assert(count >= 0);
    auto const at = place_of(size_);
    if (block_size(at.block) - at.offset >= count) {
        return count <= capacity() - size_;
    }
    // The run starts a later block, the first that holds it. A block after
    // the first starts at the index that is its own size, and the sizes
    // are the first block's times a power of two.
    auto const next = static_cast<long long>(block_start(at.block + 1));
    auto const first = static_cast<long long>(first_block_);
    auto const blocks = std::bit_ceil(
        static_cast<unsigned long long>((count + first - 1) / first));
    auto const start = std::max(next, first * static_cast<long long>(blocks));
    return start + count <= capacity();
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::size() const -> int {
    return size_;
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::capacity() const -> int {
    return std::numeric_limits<int>::max() / 2;
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::empty() const -> bool {
    return size_ == 0;
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::operator[](int index) -> T & {
    assert(index >= 0 && index < size_);
    auto const at = place_of(index);
    return blocks_[static_cast<std::size_t>(at.block)]
                  [static_cast<std::size_t>(at.offset)];
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::operator[](int index) const -> T const & {
    assert(index >= 0 && index < size_);
    auto const at = place_of(index);
    return blocks_[static_cast<std::size_t>(at.block)]
                  [static_cast<std::size_t>(at.offset)];
}

template <std::default_initializable T>
template <std::ranges::forward_range R>
constexpr auto segmented_vector<T>::find_run(R const &needle) const -> int {
    assert(!std::ranges::empty(needle));
    auto const found =
        std::views::iota(0, used_blocks()) |
        std::views::transform([this, &needle](int block) {
            auto const held = run(block);
            auto const hit = std::ranges::search(held, needle);
            return hit.empty()
                       ? -1
                       : block_start(block) +
                             static_cast<int>(hit.begin() - held.begin());
        });
    auto const first =
        std::ranges::find_if(found, [](int index) { return index >= 0; });
    return first == found.end() ? -1 : *first;
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::begin() -> iterator {
    return iterator{this, 0};
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::begin() const -> const_iterator {
    return const_iterator{this, 0};
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::end() -> iterator {
    return iterator{this, size_};
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::end() const -> const_iterator {
    return const_iterator{this, size_};
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::place_of(int index) const -> place {
    if (index < first_block_) {
        return place{0, index};
    }
    auto const block =
        std::bit_width(static_cast<unsigned>(index / first_block_));
    return place{block, index - block_start(block)};
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::block_size(int block) const -> int {
    return block == 0 ? first_block_ : first_block_ << (block - 1);
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::block_start(int block) const -> int {
    return block == 0 ? 0 : first_block_ << (block - 1);
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::used_blocks() const -> int {
    return size_ == 0 ? 0 : place_of(size_ - 1).block + 1;
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::run(int block) const -> std::span<T const> {
    assert(block >= 0 && block < used_blocks());
    auto const held = std::min(block_size(block), size_ - block_start(block));
    return std::span<T const>{blocks_[static_cast<std::size_t>(block)].data(),
                              static_cast<std::size_t>(held)};
}

template <std::default_initializable T>
constexpr auto segmented_vector<T>::allocate_through(int index) -> void {
    auto const needed = place_of(index).block + 1;
    // substrate generic algorithm: effect walk, allocating one block for
    // each number from the blocks there are to the blocks needed.
    for (auto block = static_cast<int>(std::ssize(blocks_)); block < needed;
         ++block) {
        blocks_.emplace_back(static_cast<std::size_t>(block_size(block)));
    }
}
// 40d339c4-518a-4fa7-bfae-e52a28c29635 end

} // namespace smd::kit::foundation

#endif
