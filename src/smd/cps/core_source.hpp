// src/smd/cps/core_source.hpp                                        -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CPS_CORE_SOURCE_HPP
#define SRC_SMD_CPS_CORE_SOURCE_HPP

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/result_instances.hpp>
#include <smd/cps/program_tag.hpp>

#include <algorithm>
#include <optional>
#include <string_view>

/// The front end of the compiler: a program's source, read and elaborated by
/// `smd::cl` during constant evaluation.
namespace smd::cps {

/// Storage for reading one program. None of it reaches the compiled program.
struct core_capacity {
    int datum_nodes = cl::conformance::default_datum_nodes;
    int core_nodes = cl::conformance::default_core_nodes;
    int symbols = cl::conformance::default_max_symbols;
    int name_chars = cl::conformance::default_max_name_chars;

    // HIDDEN FRIEND
    friend constexpr auto operator==(core_capacity, core_capacity)
        -> bool = default;
};

/// Storage enough for @p source: the conformance driver's for a short
/// program, and in proportion to its tokens for a long one.
[[nodiscard]] constexpr auto capacity_for(std::string_view source)
    -> core_capacity;

/// A program as the elaborator leaves it.
///
/// A program that does not read or elaborate has an @ref error and no root.
template <core_capacity Capacity>
struct elaborated_program {
    /// The tree of the whole program: its one form, or a `progn` of them.
    cl::core::core_tree<Capacity.core_nodes,
                        cl::conformance::default_core_children>
        tree{};
    /// The names, and what an empty Common Lisp image binds them to.
    cl::eval::symbol_table<Capacity.symbols, Capacity.name_chars> symbols{};
    cl::eval::standard_symbols known{};                 ///< `NIL` and `T`.
    std::optional<cl::foundation::parse_error> error{}; ///< Why it failed.
};

/// Reads, expands and elaborates every form of @p source.
template <core_capacity Capacity>
[[nodiscard]] constexpr auto elaborate_source(std::string_view source)
    -> elaborated_program<Capacity>;

/// The capacity used for the program @p Tag stands for.
template <program_tag Tag>
inline constexpr core_capacity capacity_of = capacity_for(Tag{}());

/// The program @p Tag stands for. Every use shares this one evaluation of
/// the front end.
template <program_tag Tag>
inline constexpr auto elaborated_of =
    elaborate_source<capacity_of<Tag>>(Tag{}());

} // namespace smd::cps

constexpr auto smd::cps::capacity_for(std::string_view source)
    -> core_capacity {
    // A node of a datum is an atom, a list or a quotation, and each begins
    // where the character before it cannot be part of the same atom. The
    // macro expander and the elaborator add nodes, at most about as many
    // again for the macros of the corpus.
    auto const begins = [previous = ' '](char c) mutable {
        bool const breaks = std::string_view{" \t\n()'"}.contains(previous);
        previous = c;
        return !std::string_view{" \t\n)"}.contains(c) &&
               (breaks || c == '(' || c == '\'');
    };
    int const nodes =
        static_cast<int>(std::count_if(source.begin(), source.end(), begins));
    core_capacity const least{};
    return {.datum_nodes = std::max(least.datum_nodes, nodes + 1),
            .core_nodes = std::max(least.core_nodes, 2 * nodes)};
}

template <smd::cps::core_capacity Capacity>
constexpr auto smd::cps::elaborate_source(std::string_view source)
    -> elaborated_program<Capacity> {
    namespace driver = cl::conformance;
    elaborated_program<Capacity> made;
    auto const root = cl::foundation::and_then(
        cl::eval::install_builtins(made.symbols),
        [&](cl::eval::standard_symbols known) {
            made.known = known;
            return cl::foundation::and_then(
                driver::read_and_elaborate_all<Capacity.datum_nodes,
                                               driver::default_datum_list>(
                    source, made.symbols, made.tree),
                [&](auto const &roots) {
                    return driver::detail::combine_roots(made.tree, roots);
                });
        });
    if (root.has_value()) {
        made.tree.set_root(root.value());
    } else {
        made.error = root.error();
    }
    return made;
}

#endif
