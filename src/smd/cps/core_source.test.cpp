// src/smd/cps/core_source.test.cpp                                    -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <smd/cps/core_source.hpp>
#include <smd/cps/core_source.hpp> // test 2nd include OK

#include <smd/cl/core/ast.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>

using smd::cps::capacity_for;
using smd::cps::core_capacity;
using smd::cps::elaborated_of;

namespace {

struct two_forms {
    static constexpr auto operator()() -> char const * {
        return "(+ 1 2) (if t 'a 3)";
    }
};

struct unfinished {
    static constexpr auto operator()() -> char const * {
        return "(+ 1\n   (car";
    }
};

/// Whether the root of @p program is a `progn` of @p count forms.
constexpr auto is_sequence(auto const &program, int count) -> bool {
    auto const copy = program;
    auto const &branch = copy.tree.branch(copy.tree.root());
    return std::holds_alternative<smd::cl::core::core_progn>(branch.tag) &&
           branch.children.size() == count;
}

} // namespace

TEST_CASE("CoreSourceTest - HeaderIsIdempotent") { REQUIRE(true); }

TEST_CASE("CoreSourceTest - CapacityFollowsTheSource") {
    static_assert(capacity_for("(+ 1 2)") == core_capacity{});
    // An atom and a list for each `(f)`, and the list around them.
    std::string source = "(";
    for (int form = 0; form != 1000; ++form) {
        source += "(f) ";
    }
    source += ")";
    auto const capacity = capacity_for(source);
    CHECK(capacity.datum_nodes == 2002);
    CHECK(capacity.core_nodes == 4002);
    CHECK(capacity.symbols == core_capacity{}.symbols);
}

TEST_CASE("CoreSourceTest - SeveralFormsAreASequence") {
    static_assert(!elaborated_of<two_forms>.error);
    static_assert(is_sequence(elaborated_of<two_forms>, 2));
    CHECK(is_sequence(elaborated_of<two_forms>, 2));
}

TEST_CASE("CoreSourceTest - MalformedSourceKeepsItsPosition") {
    static_assert(elaborated_of<unfinished>.error.has_value());
    static_assert(elaborated_of<unfinished>.error->where.line == 2);
    CHECK(elaborated_of<unfinished>.error->where.line == 2);
}
