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
                chain.hpp
                compile_program.hpp
                core_corpus.hpp
                core_let_value.hpp
                core_plan.hpp
                core_program.hpp
                core_runtime.hpp
                core_source.hpp
                erased_chain.hpp
                erased_receiver.hpp
                erased_sender.hpp
                expression.hpp
                frame_arena.hpp
                instructions.hpp
                linear_plan.hpp
                linear_program.hpp
                operation.hpp
                program_tag.hpp
                recursive_functions.hpp
                run_program.hpp
)
# Contraction is off for the reason given in ../cl/CMakeLists.txt: a compiled
# program must compute the float that the machine does.
target_compile_options(smd.cps INTERFACE -freflection -ffp-contract=off)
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
    INTERFACE
        cl.conformance
        cl.core
        cl.eval
        cl.foundation
        cl.symbol
        $<BUILD_INTERFACE:beman::execution_headers>
)

if(SCHEMEPOC_ENABLE_TESTING)
    find_package(Catch2 REQUIRED)

    add_executable(smd_cps_test)
    target_sources(
        smd_cps_test
        PRIVATE
            chain.test.cpp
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
            program_tag.test.cpp
            recursive_functions.test.cpp
            run_program.test.cpp
            task_baseline.test.cpp
    )
    target_link_libraries(
        smd_cps_test
        PRIVATE smd.cps beman::task_headers Catch2::Catch2WithMain
    )

    add_executable(smd_cps_core_test)
    target_sources(
        smd_cps_core_test
        PRIVATE
            core_corpus.test.cpp
            core_let_value.test.cpp
            core_plan.test.cpp
            core_program.test.cpp
            core_runtime.test.cpp
            core_source.test.cpp
    )
    target_link_libraries(
        smd_cps_core_test
        PRIVATE smd.cps Catch2::Catch2WithMain
    )

    # Three of these units and the first slice of the corpus below hold between
    # 2 and 5 GB while they compile, so this target and every slice compile
    # from the pool that ../cl/CMakeLists.txt declares for its own heavy units.
    # It is one pool because the two trees are built together, and what has to
    # be bounded is what they hold between them.
    set_property(
        TARGET smd_cps_core_test
        PROPERTY JOB_POOL_COMPILE cl_constexpr_heavy
    )

    # Compare SIZE of the supported corpus entries with the machine in each of
    # COUNT translation units; see core_corpus_slice.test.cpp.
    function(smd_cps_corpus_slices size count)
        math(EXPR limit "${size} * ${count}")
        math(EXPR last_slice "${count} - 1")
        foreach(slice RANGE ${last_slice})
            math(EXPR first "${slice} * ${size}")
            set(slice_target smd_cps_corpus_${slice})
            add_library(${slice_target} OBJECT core_corpus_slice.test.cpp)
            target_compile_definitions(
                ${slice_target}
                PRIVATE
                    SMD_CPS_SLICE_COSTLY=false
                    SMD_CPS_SLICE_FIRST=${first}
                    SMD_CPS_SLICE_SIZE=${size}
                    SMD_CPS_SLICE_LIMIT=${limit}
            )
            target_link_libraries(
                ${slice_target}
                PRIVATE smd.cps Catch2::Catch2
            )
            target_sources(
                smd_cps_core_test
                PRIVATE $<TARGET_OBJECTS:${slice_target}>
            )
            set_property(
                TARGET ${slice_target}
                PROPERTY JOB_POOL_COMPILE cl_constexpr_heavy
            )
        endforeach()
    endfunction()
    smd_cps_corpus_slices(32 32)

    # The entries that need more than the default budget for one constant
    # evaluation, with the budget that everything in ../cl is compiled with.
    # Nothing else in this package raises a compiler limit.
    add_library(smd_cps_corpus_costly OBJECT core_corpus_slice.test.cpp)
    target_compile_definitions(
        smd_cps_corpus_costly
        PRIVATE
            SMD_CPS_SLICE_COSTLY=true
            SMD_CPS_SLICE_FIRST=0
            SMD_CPS_SLICE_SIZE=1024
            SMD_CPS_SLICE_LIMIT=1024
    )
    target_compile_options(
        smd_cps_corpus_costly
        PRIVATE -fconstexpr-ops-limit=134217728
    )
    target_link_libraries(smd_cps_corpus_costly PRIVATE smd.cps Catch2::Catch2)
    target_sources(
        smd_cps_core_test
        PRIVATE $<TARGET_OBJECTS:smd_cps_corpus_costly>
    )
    set_property(
        TARGET smd_cps_corpus_costly
        PROPERTY JOB_POOL_COMPILE cl_constexpr_heavy
    )

    include(Catch)
    catch_discover_tests(smd_cps_test)
    catch_discover_tests(smd_cps_core_test)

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
    # A compiled Common Lisp program needs the machine's values, heap and
    # builtins while it runs, and nothing else of `smd::cl`.
    add_executable(smd_cps_run_core)
    target_sources(smd_cps_run_core PRIVATE run_core.cpp)
    target_link_libraries(smd_cps_run_core PRIVATE smd.cps)
    add_test(NAME smd_cps_run_core COMMAND smd_cps_run_core)
    add_test(
        NAME smd_cps_no_compiler_symbols_core
        COMMAND
            ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
            -DBINARY=$<TARGET_FILE:smd_cps_run_core>
            -DSYMBOLS=$<TARGET_FILE:smd_cps_run_core>.symbols
            "-DSOURCE_TEXT=(evenp x)" -DCORE_RUNTIME=ON -P
            ${CMAKE_CURRENT_SOURCE_DIR}/check_no_compiler_symbols.cmake
    )
    add_test(
        NAME smd_cps_no_compiler_symbols_core_control
        COMMAND
            ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
            -DBINARY=$<TARGET_FILE:smd_cps_core_test>
            -DSYMBOLS=$<TARGET_FILE:smd_cps_core_test>.symbols
            "-DSOURCE_TEXT=(evenp x)" -DCORE_RUNTIME=ON
            -DEXPECT_COMPILER_SYMBOLS=ON -P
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

    # The same for a Common Lisp program, and for one that is correct but has
    # a form the compiler does not support.
    add_executable(smd_cps_malformed_core EXCLUDE_FROM_ALL)
    target_sources(smd_cps_malformed_core PRIVATE malformed_core.cpp)
    target_link_libraries(smd_cps_malformed_core PRIVATE smd.cps)
    add_test(
        NAME smd_cps_malformed_core
        COMMAND
            ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG>
            --target smd_cps_malformed_core
    )
    set_tests_properties(
        smd_cps_malformed_core
        PROPERTIES PASS_REGULAR_EXPRESSION "error: [^\n]*line 2, column 8: "
    )
    add_executable(smd_cps_unsupported_core EXCLUDE_FROM_ALL)
    target_sources(smd_cps_unsupported_core PRIVATE unsupported_core.cpp)
    target_link_libraries(smd_cps_unsupported_core PRIVATE smd.cps)
    add_test(
        NAME smd_cps_unsupported_core
        COMMAND
            ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG>
            --target smd_cps_unsupported_core
    )
    set_tests_properties(
        smd_cps_unsupported_core
        PROPERTIES
            PASS_REGULAR_EXPRESSION
                "error: [^\n]*does not support this form: block"
    )
endif()
