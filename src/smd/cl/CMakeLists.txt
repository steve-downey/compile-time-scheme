# src/smd/cl/CMakeLists.txt                                        -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# GCC's default budget for one constant evaluation is 33554432 operations.
# Six test units have a static_assert that asks for more: the tests of
# bignum, floating, heap, machine and print in eval, and of image in
# conformance. The operations go to arithmetic on integers of many digits
# and to interning them, the shortest spelling of a float, and a call that
# makes an image grow. Three of the six, floating, print and image, ask
# for more than twice the default. Four times the default leaves them room
# without moving any check to run time.
add_compile_options($<$<CXX_COMPILER_ID:GNU>:-fconstexpr-ops-limit=134217728>)

# A constant evaluation rounds every float operation by itself. Under a GNU
# dialect GCC may fuse a multiply and an add into one rounding at run time,
# so a static_assert and an optimized build could disagree about a float.
# Contraction is off everywhere in this tree.
add_compile_options(-ffp-contract=off)

# Constant evaluation holds several gigabytes per translation unit until the
# unit ends.  Ninja runs at most two compiles from this pool at once, so a
# build fits in the memory of a CI runner; other generators ignore pools.  The
# pool takes every test target with a unit over about 3 GB: the conformance
# test and its slices, the machine test, and the macro expander test.
set_property(GLOBAL APPEND PROPERTY JOB_POOLS cl_constexpr_heavy=2)

add_subdirectory(foundation)
add_subdirectory(symbol)
add_subdirectory(reader)
add_subdirectory(printer)
add_subdirectory(core)
add_subdirectory(elaborator)
add_subdirectory(eval)
add_subdirectory(macroexpand)
add_subdirectory(conformance)
add_subdirectory(sender)
