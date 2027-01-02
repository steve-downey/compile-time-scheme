// src/smd/cl/conformance/image.hpp                                -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_CONFORMANCE_IMAGE_HPP
#define SRC_SMD_CL_CONFORMANCE_IMAGE_HPP

#include <smd/cl/conformance/driver.hpp>
#include <smd/cl/core/ast.hpp>
#include <smd/cl/eval/builtin.hpp>
#include <smd/cl/eval/machine.hpp>
#include <smd/cl/eval/outcome.hpp>
#include <smd/cl/eval/value.hpp>
#include <smd/cl/foundation/parse_error.hpp>

#include <optional>
#include <span>
#include <string_view>
#include <utility>

/// Calling into a finished program.
///
/// The report @ref smd::cl::conformance::evaluate_program returns owns the
/// symbol table, the core tree and the heap a program left behind, and every
/// handle in them is an index, so a copy of a report is a whole program that
/// has already run. Call that an image. A function the program defined is
/// elaborated in the image's core tree and bound in its symbol table, and
/// calling it needs the machine and none of the reader, the expander or the
/// elaborator.
///
/// That is the first way to run a program later than it was compiled: the
/// source is read, expanded and elaborated in one place, which may be a
/// constant evaluation, and its functions are called in another, which may
/// be run time.

namespace smd::cl::conformance {

/// Calls the function named @p name in @p image on @p args, and returns the
/// image as the call leaves it, with how the call completed as its
/// completion.
///
/// The name is looked up as the reader interns it, so a function the source
/// spells `fact` is named `"FACT"`. The arguments are values the image can
/// hold without storage of their own, such as fixnums, characters and
/// symbols the image already has; a list or a string has to be made in the
/// image's heap first, as @ref call_function_in_place describes.
///
/// The image is not changed: the call runs in a copy, and definitions and
/// assignments the call makes are in the copy that is returned.
///
/// The call runs on a new machine that goes on from the image's heap and
/// from its count of activations, so a closure in the image that captured a
/// block which has since exited finds it exited, as it would have in the
/// run that made it.
///
/// @return the image after the call. Its completion is an error if
///         @p image did not complete with a value, or if @p name names no
///         function in it.
template <eval::limits Limits, int CoreNodes, int CoreChildren, int MaxSymbols,
          int MaxNameChars>
[[nodiscard]] constexpr auto
call_function(basic_program_report<Limits, CoreNodes, CoreChildren, MaxSymbols,
                                   MaxNameChars> const &image,
              std::string_view name, std::span<eval::value const> args)
    -> basic_program_report<Limits, CoreNodes, CoreChildren, MaxSymbols,
                            MaxNameChars>;

/// Calls the function named @p name in @p image on @p args, in the image
/// itself, and returns how the call completed.
///
/// This is @ref call_function without its copy of the image. The machine
/// is given the image's heap and gives it back. A heap that grows is moved
/// each way, so a call into an image whose storage grows costs what the
/// call does and not what the image holds. A fixed heap is arrays, and is
/// copied each way.
///
/// An argument that needs storage, such as a string or a list, is made in
/// `image.store` before the call, and a result that has storage is read
/// from `image.store` after it.
///
/// `image.how` is not changed. It stays the completion of the program that
/// built the image, so an image can still be called after a call into it
/// has failed. What the failed call had changed in the image by then stays
/// changed, except that a special variable it had bound has the value it
/// had before the call.
///
/// @return how the call completed: an error if @p image did not complete
///         with a value, or if @p name names no function in it.
template <eval::limits Limits, int CoreNodes, int CoreChildren, int MaxSymbols,
          int MaxNameChars>
[[nodiscard]] constexpr auto
call_function_in_place(basic_program_report<Limits, CoreNodes, CoreChildren,
                                            MaxSymbols, MaxNameChars> &image,
                       std::string_view name, std::span<eval::value const> args)
    -> eval::outcome;

/// Returns @p image with storage that grows: the same program, names and
/// objects, each object under the handle it has in @p image, in a report
/// whose machine allocates cells, characters, digits, closures and frames
/// as a call needs them and has no budget of steps.
///
/// An image the compiler built has capacities, because a constant has a
/// size. A call into it has only what the program left of them. A call
/// into what this returns is bounded by memory, and reclaims nothing.
///
/// What it returns allocates, so it is not usable as a constant, though a
/// constant evaluation may make one and call into it.
template <eval::limits Limits, int CoreNodes, int CoreChildren, int MaxSymbols,
          int MaxNameChars>
    requires(!Limits.grows)
[[nodiscard]] constexpr auto with_growing_storage(
    basic_program_report<Limits, CoreNodes, CoreChildren, MaxSymbols,
                         MaxNameChars> const &image)
    -> basic_program_report<eval::growing(Limits), CoreNodes, CoreChildren,
                            MaxSymbols, MaxNameChars>;

template <eval::limits Limits, int CoreNodes, int CoreChildren, int MaxSymbols,
          int MaxNameChars>
    requires(!Limits.grows)
constexpr auto with_growing_storage(
    basic_program_report<Limits, CoreNodes, CoreChildren, MaxSymbols,
                         MaxNameChars> const &image)
    -> basic_program_report<eval::growing(Limits), CoreNodes, CoreChildren,
                            MaxSymbols, MaxNameChars> {
    basic_program_report<eval::growing(Limits), CoreNodes, CoreChildren,
                         MaxSymbols, MaxNameChars>
        grown;
    grown.how = image.how;
    grown.known = image.known;
    grown.witness_defined = image.witness_defined;
    grown.activations = image.activations;
    grown.program = image.program;
    grown.symbols = image.symbols;
    grown.store = eval::growing_heap{image.store};
    return grown;
}

template <eval::limits Limits, int CoreNodes, int CoreChildren, int MaxSymbols,
          int MaxNameChars>
constexpr auto
call_function_in_place(basic_program_report<Limits, CoreNodes, CoreChildren,
                                            MaxSymbols, MaxNameChars> &image,
                       std::string_view name, std::span<eval::value const> args)
    -> eval::outcome {
    using table_type = eval::symbol_table<MaxSymbols, MaxNameChars>;
    using program_type = core::core_tree<CoreNodes, CoreChildren>;

    if (!image.how.is_value()) {
        return eval::outcome{foundation::parse_error{
            {}, "the image did not complete with a value"}};
    }
    auto const id = image.symbols.find(name);
    auto const target = id ? image.symbols.function(*id) : std::nullopt;
    if (!target) {
        return eval::outcome{
            foundation::parse_error{{}, "the image has no such function"}};
    }
    eval::machine<Limits, program_type, table_type> running{
        image.program, image.symbols, image.known};
    running.store() = std::move(image.store);
    running.continue_activations_from(image.activations);
    auto done = running.call(*target, args);
    image.store = std::move(running.store());
    image.activations = running.activations();
    return done;
}

template <eval::limits Limits, int CoreNodes, int CoreChildren, int MaxSymbols,
          int MaxNameChars>
constexpr auto
call_function(basic_program_report<Limits, CoreNodes, CoreChildren, MaxSymbols,
                                   MaxNameChars> const &image,
              std::string_view name, std::span<eval::value const> args)
    -> basic_program_report<Limits, CoreNodes, CoreChildren, MaxSymbols,
                            MaxNameChars> {
    auto next = image;
    next.how = call_function_in_place(next, name, args);
    return next;
}

} // namespace smd::cl::conformance

#endif
