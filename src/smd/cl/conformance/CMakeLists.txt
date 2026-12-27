# src/smd/cl/conformance/CMakeLists.txt                            -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

add_library(cl.conformance INTERFACE)
target_sources(
    cl.conformance
    INTERFACE
        FILE_SET cl_conformance_headers
            TYPE HEADERS
            BASE_DIRS ${PROJECT_SOURCE_DIR}/src
            FILES corpus.hpp driver.hpp sbcl_oracle.hpp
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

if(SCHEMEPOC_ENABLE_TESTING)
    find_package(Catch2 REQUIRED)

    add_executable(cl_conformance_test)
    target_sources(
        cl_conformance_test
        PRIVATE
            corpus.test.cpp
            driver.test.cpp
            reader_differential.test.cpp
            sbcl_differential.test.cpp
    )
    target_link_libraries(
        cl_conformance_test
        PRIVATE cl.conformance Catch2::Catch2WithMain
    )

    # Constant evaluation holds several gigabytes per translation unit until
    # the unit ends.  Ninja runs at most two of these compiles at once, so a
    # build fits in the memory of a CI runner.  Other generators ignore pools.
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS cl_constexpr_heavy=2)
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

    cl_corpus_slices(ansi_test_adapted 48 1)
    cl_corpus_slices(spec_derived 48 1)
    cl_corpus_slices(function_values 48 1)
    cl_corpus_slices(optional_rest 48 1)
    cl_corpus_slices(keyword_aux 32 2)
    cl_corpus_slices(lexical_bindings 48 1)
    cl_corpus_slices(special_variables 48 1)
    cl_corpus_slices(host_conditionals 48 1)
    cl_corpus_slices(backquote_gensym 48 1)
    cl_corpus_slices(macro_functions 12 4)
    cl_corpus_slices(macro_integration 16 3)
    cl_corpus_slices(nonlocal_control 32 3)
    cl_corpus_slices(multiple_values 32 3)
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

    include(Catch)
    catch_discover_tests(cl_conformance_test)
endif()
