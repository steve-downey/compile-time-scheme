# src/smd/cl/macroexpand/CMakeLists.txt                             -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

add_library(cl.macroexpand INTERFACE)
target_sources(
    cl.macroexpand
    INTERFACE
        FILE_SET cl_macroexpand_headers
            TYPE HEADERS
            BASE_DIRS ${PROJECT_SOURCE_DIR}/src
            FILES datum_value.hpp expand.hpp macro_lambda.hpp
)
target_link_libraries(
    cl.macroexpand
    INTERFACE cl.eval cl.foundation cl.reader cl.symbol
)

if(SCHEMEPOC_ENABLE_TESTING)
    find_package(Catch2 REQUIRED)

    add_executable(cl_macroexpand_test)
    target_sources(
        cl_macroexpand_test
        PRIVATE datum_value.test.cpp expand.test.cpp macro_lambda.test.cpp
    )
    target_link_libraries(
        cl_macroexpand_test
        PRIVATE cl.macroexpand Catch2::Catch2WithMain
    )
    # expand.test.cpp is one of the heavy compiles; see ../CMakeLists.txt.
    set_property(
        TARGET cl_macroexpand_test
        PROPERTY JOB_POOL_COMPILE cl_constexpr_heavy
    )

    include(Catch)
    catch_discover_tests(cl_macroexpand_test)
endif()
