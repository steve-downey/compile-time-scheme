// src/smd/cl/eval/builtin_image.test.cpp                         -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cl/eval/builtin_image.hpp>
#include <smd/cl/eval/builtin_image.hpp> // test 2nd include OK

#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/value.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using smd::cl::eval::builtins;
using smd::cl::eval::install_builtins;
using smd::cl::eval::installed_builtins;
using smd::cl::eval::symbol_table;

namespace {

using table_type = symbol_table<384, 3072>;

// The image is what installing into a new table gives: the same result,
// the same number of entries, and each builtin under the same id with the
// same binding.
constexpr auto the_image_is_a_newly_installed_table() -> bool {
    table_type fresh;
    auto const known = install_builtins(fresh);
    auto const &image = installed_builtins<table_type>;
    return known.has_value() && image.known.has_value() &&
           image.known.value() == known.value() &&
           image.symbols.size() == fresh.size() &&
           std::ranges::all_of(builtins, [&](auto const &entry) {
               auto const id = image.symbols.find(entry.name);
               return id && id == fresh.find(entry.name) &&
                      image.symbols.function(*id) == fresh.function(*id);
           });
}

// A program changes its own copy. The image is what the next copy is
// taken from, so it must not see the change.
constexpr auto a_copy_changes_without_changing_the_image() -> bool {
    auto mine = installed_builtins<table_type>.symbols;
    auto const size = mine.size();
    mine.intern("NOT-A-BUILTIN");
    return mine.size() == size + 1 &&
           installed_builtins<table_type>.symbols.size() == size &&
           !installed_builtins<table_type>.symbols.find("NOT-A-BUILTIN");
}

// A table too small for the builtins makes an image that says so, as
// installing into that table does.
constexpr auto a_table_too_small_makes_an_image_of_the_failure() -> bool {
    return !installed_builtins<symbol_table<4, 512>>.known.has_value() &&
           !installed_builtins<symbol_table<192, 64>>.known.has_value();
}

} // namespace

static_assert(the_image_is_a_newly_installed_table());
static_assert(a_copy_changes_without_changing_the_image());
static_assert(a_table_too_small_makes_an_image_of_the_failure());

TEST_CASE("BuiltinImageTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("BuiltinImageTest - ImageIsANewlyInstalledTable") {
    CHECK(the_image_is_a_newly_installed_table());
}

TEST_CASE("BuiltinImageTest - CopiesAreIndependent") {
    CHECK(a_copy_changes_without_changing_the_image());
}

TEST_CASE("BuiltinImageTest - TooSmallATableIsDiagnosed") {
    CHECK(a_table_too_small_makes_an_image_of_the_failure());
}
