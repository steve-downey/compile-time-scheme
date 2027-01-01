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
                erased_chain.hpp
                erased_receiver.hpp
                erased_sender.hpp
                expression.hpp
                frame_arena.hpp
                instructions.hpp
                linear_plan.hpp
                linear_program.hpp
                operation.hpp
                recursive_functions.hpp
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
            erased_chain.test.cpp
            erased_receiver.test.cpp
            erased_resume.test.cpp
            erased_sender.test.cpp
            expression.test.cpp
            frame_arena.test.cpp
            instructions.test.cpp
            linear_chain.test.cpp
            linear_plan.test.cpp
            linear_program.test.cpp
            operation.test.cpp
            recursive_functions.test.cpp
            run_program.test.cpp
            task_baseline.test.cpp
    )
    target_link_libraries(
        smd_cps_test
        PRIVATE smd.cps beman::task_headers Catch2::Catch2WithMain
    )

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

    # A program called from two function bodies is instantiated once through
    # the erased receiver, and once for each caller without it.
    add_executable(smd_cps_two_callers)
    add_executable(smd_cps_two_callers_direct)
    target_compile_definitions(
        smd_cps_two_callers_direct
        PRIVATE SMD_CPS_CALL_DIRECTLY
    )
    foreach(name IN ITEMS smd_cps_two_callers smd_cps_two_callers_direct)
        target_sources(${name} PRIVATE two_callers.cpp)
        target_link_libraries(${name} PRIVATE smd.cps)
        add_test(NAME ${name} COMMAND ${name})
        set(expected 1)
        if(name STREQUAL "smd_cps_two_callers_direct")
            set(expected 2)
        endif()
        add_test(
            NAME ${name}_instantiations
            COMMAND
                ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
                -DBINARY=$<TARGET_FILE:${name}>
                -DSYMBOLS=$<TARGET_FILE:${name}>.symbols -DEXPECTED=${expected}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/check_instantiation_count.cmake
        )
    endforeach()

    # `task` cannot stand in for the erased sender in a constant expression.
    add_executable(smd_cps_task_in_constant EXCLUDE_FROM_ALL)
    target_sources(smd_cps_task_in_constant PRIVATE task_in_constant.cpp)
    target_link_libraries(
        smd_cps_task_in_constant
        PRIVATE smd.cps beman::task_headers
    )
    add_test(
        NAME smd_cps_task_in_constant
        COMMAND
            ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG>
            --target smd_cps_task_in_constant
    )
    set_tests_properties(
        smd_cps_task_in_constant
        PROPERTIES
            PASS_REGULAR_EXPRESSION
                "error: [^\n]*co_return[^\n]*cannot be used in a [^\n]*constexpr"
    )
endif()
