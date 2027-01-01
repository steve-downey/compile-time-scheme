# src/smd/cl/eval/CMakeLists.txt                                   -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

add_library(cl.eval INTERFACE)
target_sources(
    cl.eval
    INTERFACE
        FILE_SET cl_eval_headers
            TYPE HEADERS
            BASE_DIRS ${PROJECT_SOURCE_DIR}/src
            FILES
                bignum.hpp
                builtin.hpp
                builtin_image.hpp
                condition.hpp
                environment.hpp
                floating.hpp
                print.hpp
                heap.hpp
                machine.hpp
                outcome.hpp
                rational.hpp
                text.hpp
                value.hpp
)
target_link_libraries(cl.eval INTERFACE cl.core cl.foundation cl.symbol)

if(SCHEMEPOC_ENABLE_TESTING)
    find_package(Catch2 REQUIRED)

    add_executable(cl_eval_test)
    target_sources(
        cl_eval_test
        PRIVATE
            bignum.test.cpp
            builtin.test.cpp
            builtin_image.test.cpp
            condition.test.cpp
            environment.test.cpp
            floating.test.cpp
            print.test.cpp
            heap.test.cpp
            machine.test.cpp
            outcome.test.cpp
            rational.test.cpp
            text.test.cpp
            value.test.cpp
    )
    target_link_libraries(
        cl_eval_test
        PRIVATE cl.elaborator cl.eval cl.reader Catch2::Catch2WithMain
    )
    # machine.test.cpp is one of the heavy compiles; see ../CMakeLists.txt.
    set_property(
        TARGET cl_eval_test
        PROPERTY JOB_POOL_COMPILE cl_constexpr_heavy
    )

    include(Catch)
    catch_discover_tests(cl_eval_test)
endif()
