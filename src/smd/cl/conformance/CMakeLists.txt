# src/smd/cl/conformance/CMakeLists.txt                            -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

add_library(cl.conformance INTERFACE)
target_sources(
    cl.conformance
    INTERFACE
        FILE_SET cl_conformance_headers
            TYPE HEADERS
            BASE_DIRS ${PROJECT_SOURCE_DIR}/src
            FILES corpus.hpp driver.hpp image.hpp sbcl_oracle.hpp
)
target_link_libraries(
    cl.conformance
    INTERFACE
        cl.core
        cl.elaborator
        cl.eval
        cl.foundation
        cl.macroexpand
        cl.printer
        cl.reader
        cl.symbol
)

# The driver at its default capacities, and calls into an image whose
# storage grows, each compiled once; see compiled_driver.hpp and
# compiled_image.hpp. It is built only for a target that links it.
add_library(cl.conformance.compiled STATIC EXCLUDE_FROM_ALL)
target_sources(
    cl.conformance.compiled
    PRIVATE compiled_driver.cpp compiled_image.cpp
    PUBLIC
        FILE_SET cl_conformance_compiled_headers
            TYPE HEADERS
            BASE_DIRS ${PROJECT_SOURCE_DIR}/src
            FILES compiled_driver.hpp compiled_image.hpp
)
target_link_libraries(cl.conformance.compiled PUBLIC cl.conformance)
# It compiles the whole pipeline for run time; see ../CMakeLists.txt.
set_property(
    TARGET cl.conformance.compiled
    PROPERTY JOB_POOL_COMPILE cl_constexpr_heavy
)

if(SCHEMEPOC_ENABLE_TESTING)
    find_package(Catch2 REQUIRED)

    add_executable(cl_conformance_test)
    target_sources(
        cl_conformance_test
        PRIVATE
            compiled_driver.test.cpp
            compiled_image.test.cpp
            corpus.test.cpp
            driver.test.cpp
            driver_keyword_lists.test.cpp
            driver_lambda_lists.test.cpp
            driver_macros.test.cpp
            image.test.cpp
            reader_differential.test.cpp
            sbcl_differential.test.cpp
    )
    target_link_libraries(
        cl_conformance_test
        PRIVATE cl.conformance cl.conformance.compiled Catch2::Catch2WithMain
    )

    # The heaviest compile of all; see ../CMakeLists.txt.
    set_property(
        TARGET cl_conformance_test
        PROPERTY JOB_POOL_COMPILE cl_constexpr_heavy
    )

    # Verify TABLE at compile time, SIZE cases per translation unit, in COUNT
    # units; see corpus_slice.test.cpp.
    function(cl_corpus_slices table size count)
        math(EXPR limit "${size} * ${count}")
        math(EXPR last_slice "${count} - 1")
        foreach(slice RANGE ${last_slice})
            math(EXPR first "${slice} * ${size}")
            set(slice_target cl_corpus_${table}_${slice})
            add_library(${slice_target} OBJECT corpus_slice.test.cpp)
            target_compile_definitions(
                ${slice_target}
                PRIVATE
                    SMD_CL_CORPUS_TABLE=${table}
                    SMD_CL_CORPUS_SLICE_FIRST=${first}
                    SMD_CL_CORPUS_SLICE_SIZE=${size}
                    SMD_CL_CORPUS_SLICE_LIMIT=${limit}
            )
            target_link_libraries(${slice_target} PRIVATE cl.conformance)
            set_property(
                TARGET ${slice_target}
                PROPERTY JOB_POOL_COMPILE cl_constexpr_heavy
            )
            target_sources(
                cl_conformance_test
                PRIVATE $<TARGET_OBJECTS:${slice_target}>
            )
        endforeach()
    endfunction()

    cl_corpus_slices(ansi_test_adapted 16 3)
    cl_corpus_slices(spec_derived 16 3)
    cl_corpus_slices(function_values 16 3)
    cl_corpus_slices(optional_rest 16 3)
    cl_corpus_slices(keyword_aux 16 4)
    cl_corpus_slices(lexical_bindings 16 3)
    cl_corpus_slices(special_variables 12 4)
    cl_corpus_slices(host_conditionals 16 3)
    cl_corpus_slices(backquote_gensym 16 3)
    cl_corpus_slices(macro_functions 12 4)
    cl_corpus_slices(macro_integration 16 3)
    cl_corpus_slices(nonlocal_control 16 6)
    cl_corpus_slices(multiple_values 16 6)
    cl_corpus_slices(conditions 8 14)
    cl_corpus_slices(restarts 6 19)
    cl_corpus_slices(list_sequences 8 17)
    cl_corpus_slices(list_library 8 17)
    cl_corpus_slices(characters_and_strings 8 20)
    cl_corpus_slices(string_sequences 8 19)
    cl_corpus_slices(vectors 8 18)
    cl_corpus_slices(places 8 16)
    cl_corpus_slices(place_macros 8 16)
    cl_corpus_slices(destructive_sequences 8 17)
    cl_corpus_slices(integer_arithmetic 10 15)
    cl_corpus_slices(bignums 10 12)
    cl_corpus_slices(ratios 10 13)
    cl_corpus_slices(integer_functions 10 15)
    cl_corpus_slices(floats 10 21)
    cl_corpus_slices(value_printer 10 18)
    cl_corpus_slices(float_functions 10 25)
    cl_corpus_slices(map_and_coerce 10 21)
    cl_corpus_slices(string_streams 10 20)

    include(Catch)
    catch_discover_tests(cl_conformance_test)
endif()
