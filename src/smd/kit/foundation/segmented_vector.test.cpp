// src/smd/kit/foundation/segmented_vector.test.cpp                  -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/kit/foundation/segmented_vector.hpp>
#include <smd/kit/foundation/segmented_vector.hpp> // test 2nd include OK

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <iterator>
#include <ranges>
#include <utility>

using smd::kit::foundation::segmented_vector;

static_assert(std::bidirectional_iterator<segmented_vector<int>::iterator>);
static_assert(
    std::bidirectional_iterator<segmented_vector<int>::const_iterator>);
static_assert(std::ranges::bidirectional_range<segmented_vector<int>>);
static_assert(std::ranges::common_range<segmented_vector<int> const>);

namespace {

// A vector whose first block holds four elements, with the numbers from
// zero up to @p count in it.
constexpr auto counting(int count) -> segmented_vector<int> {
    segmented_vector<int> xs{4};
    xs.append_range(std::views::iota(0, count));
    return xs;
}

constexpr auto a_new_vector_is_empty() -> bool {
    segmented_vector<int> const xs;
    return xs.empty() && xs.size() == 0 && xs.begin() == xs.end() &&
           xs.capacity() > 1'000'000;
}

// Blocks of four, four, eight and sixteen: every index is found by
// arithmetic, on both sides of each block's edge.
constexpr auto elements_are_found_in_every_block() -> bool {
    auto const xs = counting(32);
    return xs.size() == 32 && std::ranges::equal(xs, std::views::iota(0, 32)) &&
           std::ranges::all_of(std::views::iota(0, 32),
                               [&xs](int index) { return xs[index] == index; });
}

// The property the type is for: a reference taken before the vector grows
// is to the same element after it.
constexpr auto a_reference_outlives_growth() -> bool {
    segmented_vector<int> xs{4};
    xs.push_back(7);
    auto const &first = xs[0];
    auto const *const before = &first;
    xs.append_range(std::views::iota(0, 1000));
    return &xs[0] == before && first == 7 && xs.size() == 1001;
}

constexpr auto elements_are_read_last_to_first() -> bool {
    auto const xs = counting(9);
    return std::ranges::equal(xs | std::views::reverse,
                              std::views::iota(0, 9) | std::views::reverse);
}

constexpr auto an_element_is_assigned_through_its_reference() -> bool {
    auto xs = counting(9);
    xs[8] = -1;
    *xs.begin() = -2;
    return xs[8] == -1 && xs[0] == -2 && xs[7] == 7;
}

// A pop then a push reuses the slot, across a block's edge too.
constexpr auto a_pop_then_a_push_reuses_the_slot() -> bool {
    auto xs = counting(5);
    xs.pop_back();
    xs.pop_back();
    xs.push_back(40);
    xs.push_back(50);
    xs.push_back(60);
    return xs.size() == 6 && xs[3] == 40 && xs[4] == 50 && xs[5] == 60;
}

// Three elements are in a block of four. A run of two has no room there,
// so the fourth is filled and the run starts the next block.
constexpr auto a_reserved_run_is_contiguous() -> bool {
    auto xs = counting(3);
    xs.reserve_contiguous(2);
    auto const start = xs.size();
    xs.push_back(8);
    xs.push_back(9);
    return start == 4 && xs[3] == 0 && &xs[start] + 1 == &xs[start + 1] &&
           xs.size() == 6;
}

// A run with room where the next element goes is not moved.
constexpr auto a_run_with_room_is_not_moved() -> bool {
    auto xs = counting(2);
    xs.reserve_contiguous(2);
    xs.reserve_contiguous(0);
    return xs.size() == 2;
}

// A run longer than the next blocks passes over them: twenty elements go
// in the first block that holds twenty, which is the fifth, at index 32.
constexpr auto a_long_run_passes_over_short_blocks() -> bool {
    auto xs = counting(1);
    xs.reserve_contiguous(20);
    auto const start = xs.size();
    xs.append_range(std::views::iota(100, 120));
    return start == 32 &&
           std::ranges::all_of(std::views::iota(1, 32),
                               [&xs](int index) { return xs[index] == 0; }) &&
           std::ranges::all_of(std::views::iota(0, 19), [&xs, start](int i) {
               return &xs[start + i] + 1 == &xs[start + i + 1];
           });
}

// What a reservation passes over is filled again, so a vector that held
// something there and popped it is equal to one that never did.
constexpr auto what_is_passed_over_is_value_initialized() -> bool {
    auto xs = counting(4);
    xs.pop_back();
    xs.reserve_contiguous(4);
    auto ys = counting(3);
    ys.push_back(0);
    return xs.size() == 4 && xs[3] == 0 && xs == ys;
}

// Room for a run counts what is passed over to reach it, and a run the
// indexes cannot number has none.
constexpr auto room_for_a_run_counts_what_is_passed_over() -> bool {
    auto const xs = counting(3);
    return xs.has_contiguous_room(0) && xs.has_contiguous_room(1) &&
           xs.has_contiguous_room(2) && xs.has_contiguous_room(1 << 20) &&
           !xs.has_contiguous_room(xs.capacity()) &&
           // A run of just over half the capacity fits by its length, and
           // not in the block it would have to start.
           !xs.has_contiguous_room(xs.capacity() / 2 + 2) &&
           segmented_vector<int>{}.has_contiguous_room(
               segmented_vector<int>{}.capacity() / 2);
}

constexpr auto a_run_is_found_where_it_is_contiguous() -> bool {
    auto const xs = counting(10);
    return xs.find_run(std::array{5, 6}) == 5 &&
           xs.find_run(std::array{8, 9}) == 8 &&
           xs.find_run(std::array{0}) == 0 &&
           xs.find_run(std::array{9, 10}) == -1 &&
           // Three and four are in different blocks.
           xs.find_run(std::array{3, 4}) == -1 &&
           segmented_vector<int>{}.find_run(std::array{0}) == -1;
}

// The whole range is in the first block, however long it is.
constexpr auto a_vector_made_from_a_range_is_contiguous() -> bool {
    segmented_vector<int> const xs{std::from_range, std::views::iota(0, 3000)};
    return xs.size() == 3000 && xs[2999] == 2999 &&
           xs.find_run(std::array{1023, 1024, 1025}) == 1023 &&
           &xs[0] + 2999 == &xs[2999];
}

constexpr auto a_copy_is_equal_and_separate() -> bool {
    auto const xs = counting(9);
    auto ys = xs;
    auto const same = ys == xs;
    ys[8] = 80;
    ys.push_back(90);
    return same && ys != xs && xs.size() == 9 && xs[8] == 8 && &xs[0] != &ys[0];
}

constexpr auto a_move_leaves_its_source_empty() -> bool {
    auto xs = counting(9);
    auto const *const first = &xs[0];
    auto const ys = std::move(xs);
    segmented_vector<int> zs;
    zs = counting(3);
    // NOLINTNEXTLINE(bugprone-use-after-move): the moved-from state is
    // what is under test.
    return xs.empty() && ys.size() == 9 && &ys[0] == first && zs.size() == 3;
}

constexpr auto vectors_are_compared_by_their_elements() -> bool {
    // The first block's size is not part of a vector's value.
    segmented_vector<int> wide{64};
    wide.append_range(std::views::iota(0, 9));
    return wide == counting(9) && counting(9) != counting(8) &&
           segmented_vector<int>{} == segmented_vector<int>{4};
}

} // namespace

static_assert(a_new_vector_is_empty());
static_assert(elements_are_found_in_every_block());
static_assert(a_reference_outlives_growth());
static_assert(elements_are_read_last_to_first());
static_assert(an_element_is_assigned_through_its_reference());
static_assert(a_pop_then_a_push_reuses_the_slot());
static_assert(a_reserved_run_is_contiguous());
static_assert(a_run_with_room_is_not_moved());
static_assert(a_long_run_passes_over_short_blocks());
static_assert(what_is_passed_over_is_value_initialized());
static_assert(room_for_a_run_counts_what_is_passed_over());
static_assert(a_run_is_found_where_it_is_contiguous());
static_assert(a_vector_made_from_a_range_is_contiguous());
static_assert(a_copy_is_equal_and_separate());
static_assert(a_move_leaves_its_source_empty());
static_assert(vectors_are_compared_by_their_elements());

TEST_CASE("SegmentedVectorTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("SegmentedVectorTest - ElementsAndGrowth") {
    CHECK(a_new_vector_is_empty());
    CHECK(elements_are_found_in_every_block());
    CHECK(a_reference_outlives_growth());
    CHECK(elements_are_read_last_to_first());
    CHECK(an_element_is_assigned_through_its_reference());
    CHECK(a_pop_then_a_push_reuses_the_slot());
}

TEST_CASE("SegmentedVectorTest - ContiguousRuns") {
    CHECK(a_reserved_run_is_contiguous());
    CHECK(a_run_with_room_is_not_moved());
    CHECK(a_long_run_passes_over_short_blocks());
    CHECK(what_is_passed_over_is_value_initialized());
    CHECK(room_for_a_run_counts_what_is_passed_over());
    CHECK(a_run_is_found_where_it_is_contiguous());
    CHECK(a_vector_made_from_a_range_is_contiguous());
}

TEST_CASE("SegmentedVectorTest - CopyMoveAndEquality") {
    CHECK(a_copy_is_equal_and_separate());
    CHECK(a_move_leaves_its_source_empty());
    CHECK(vectors_are_compared_by_their_elements());
}
