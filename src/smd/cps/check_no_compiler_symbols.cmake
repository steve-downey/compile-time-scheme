# src/smd/cps/check_no_compiler_symbols.cmake                    -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# Usage:
#   cmake -DNM=<nm> -DBINARY=<file> -DSYMBOLS=<scratch file>
#         [-DEXPECT_COMPILER_SYMBOLS=ON] -P check_no_compiler_symbols.cmake
#
# Fails if BINARY contains a symbol from the expression tree, its parser or the
# generator. With EXPECT_COMPILER_SYMBOLS it fails if BINARY contains none,
# which shows on a binary that does parse at runtime that the pattern below
# recognises what it is looking for.

execute_process(
    COMMAND "${NM}" -C "${BINARY}"
    OUTPUT_FILE "${SYMBOLS}"
    ERROR_VARIABLE errors
    RESULT_VARIABLE status
)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "${NM} failed on ${BINARY}: ${errors}")
endif()

# A stripped or unreadable binary must not pass for a clean one.
file(STRINGS "${SYMBOLS}" main_symbol REGEX " T main$")
if(NOT main_symbol)
    message(FATAL_ERROR "no symbol for main in ${BINARY}")
endif()

# Every namespace, type and function the parser, the tree and the generator
# are made of.
file(
    STRINGS "${SYMBOLS}"
    found
    REGEX
        "smd::(cl|kit)::|std::meta::|smd::cps::(parse_expression|expression|literal_term|variable_term|compile_|detail::(to_decimal|parse_machine|open_form|as_|position_of|generate))"
)
list(LENGTH found count)

if(EXPECT_COMPILER_SYMBOLS)
    if(count EQUAL 0)
        message(FATAL_ERROR "expected compiler symbols in ${BINARY}")
    endif()
    message(STATUS "${count} compiler symbols, as expected")
    return()
endif()

if(NOT count EQUAL 0)
    list(JOIN found "\n" lines)
    message(FATAL_ERROR "compiler symbols in ${BINARY}:\n${lines}")
endif()
message(STATUS "no compiler symbols")
