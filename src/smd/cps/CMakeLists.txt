# src/smd/cps/CMakeLists.txt                                     -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# This playground is the only part of the project that needs reflection, so the
# flag belongs to its target, and a compiler without it skips the package.
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-freflection SMD_CPS_HAVE_REFLECTION)
if(NOT SMD_CPS_HAVE_REFLECTION)
    message(STATUS "smd.cps: skipped, compiler does not accept -freflection")
    return()
endif()

add_library(smd.cps INTERFACE)
target_sources(
    smd.cps
    INTERFACE
        FILE_SET smd_cps_headers
            TYPE HEADERS
            BASE_DIRS ${PROJECT_SOURCE_DIR}/src
            FILES
                compile_program.hpp
                expression.hpp
                instructions.hpp
                linear_plan.hpp
                linear_program.hpp
                operation.hpp
                run_program.hpp
)
target_compile_options(smd.cps INTERFACE -freflection)
# gcov 16 and 17 fail an assertion in add_line_counts on the data of a function
# template that returns by a musttail call from both arms of an if constexpr,
# which is what a program chained by tail calls is made of. A coverage build
# therefore leaves the functions defined in this package uninstrumented. The
# option does nothing in a build that is not instrumented.
target_compile_options(
    smd.cps
    INTERFACE $<BUILD_INTERFACE:-fprofile-exclude-files=.*/smd/cps/.*>
)
target_link_libraries(
    smd.cps
    INTERFACE cl.foundation $<BUILD_INTERFACE:beman::execution_headers>
)

if(SCHEMEPOC_ENABLE_TESTING)
    find_package(Catch2 REQUIRED)

    add_executable(smd_cps_test)
    target_sources(
        smd_cps_test
        PRIVATE
            compile_program.test.cpp
            expression.test.cpp
            instructions.test.cpp
            linear_chain.test.cpp
            linear_plan.test.cpp
            linear_program.test.cpp
            operation.test.cpp
            run_program.test.cpp
    )
    target_link_libraries(smd_cps_test PRIVATE smd.cps Catch2::Catch2WithMain)

    include(Catch)
    catch_discover_tests(smd_cps_test)

    # An executable that only uses a compiled program must run, and must
    # contain nothing of the parser, the tree or the plan. The test binary,
    # which does parse at runtime, is the control for the check itself.
    add_executable(smd_cps_run_compiled)
    target_sources(smd_cps_run_compiled PRIVATE run_compiled.cpp)
    target_link_libraries(smd_cps_run_compiled PRIVATE smd.cps)
    add_test(NAME smd_cps_run_compiled COMMAND smd_cps_run_compiled)
    add_test(
        NAME smd_cps_no_compiler_symbols
        COMMAND
            ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
            -DBINARY=$<TARGET_FILE:smd_cps_run_compiled>
            -DSYMBOLS=$<TARGET_FILE:smd_cps_run_compiled>.symbols -P
            ${CMAKE_CURRENT_SOURCE_DIR}/check_no_compiler_symbols.cmake
    )
    add_executable(smd_cps_run_linear)
    target_sources(smd_cps_run_linear PRIVATE run_linear.cpp)
    target_link_libraries(smd_cps_run_linear PRIVATE smd.cps)
    add_test(NAME smd_cps_run_linear COMMAND smd_cps_run_linear)
    add_test(
        NAME smd_cps_no_compiler_symbols_linear
        COMMAND
            ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
            -DBINARY=$<TARGET_FILE:smd_cps_run_linear>
            -DSYMBOLS=$<TARGET_FILE:smd_cps_run_linear>.symbols
            "-DSOURCE_TEXT=(* x x)" -P
            ${CMAKE_CURRENT_SOURCE_DIR}/check_no_compiler_symbols.cmake
    )
    add_test(
        NAME smd_cps_no_compiler_symbols_control
        COMMAND
            ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
            -DBINARY=$<TARGET_FILE:smd_cps_test>
            -DSYMBOLS=$<TARGET_FILE:smd_cps_test>.symbols
            "-DSOURCE_TEXT=(* (- x -1) 2)" -DEXPECT_COMPILER_SYMBOLS=ON -P
            ${CMAKE_CURRENT_SOURCE_DIR}/check_no_compiler_symbols.cmake
    )

    # Malformed source must be a diagnostic that names the problem, in either
    # encoding.
    add_executable(smd_cps_malformed_source EXCLUDE_FROM_ALL)
    target_sources(smd_cps_malformed_source PRIVATE malformed_source.cpp)
    target_link_libraries(smd_cps_malformed_source PRIVATE smd.cps)
    add_test(
        NAME smd_cps_malformed_source
        COMMAND
            ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG>
            --target smd_cps_malformed_source
    )
    add_executable(smd_cps_malformed_linear EXCLUDE_FROM_ALL)
    target_sources(smd_cps_malformed_linear PRIVATE malformed_linear.cpp)
    target_link_libraries(smd_cps_malformed_linear PRIVATE smd.cps)
    add_test(
        NAME smd_cps_malformed_linear
        COMMAND
            ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG>
            --target smd_cps_malformed_linear
    )
    set_tests_properties(
        smd_cps_malformed_source
        smd_cps_malformed_linear
        PROPERTIES
            PASS_REGULAR_EXPRESSION
                "error: [^\n]*line 2, column 5: expected an operator"
    )
endif()
