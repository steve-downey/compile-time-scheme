# src/smd/cps/check_no_compiler_symbols.cmake                    -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# Usage:
#   cmake -DNM=<nm> -DBINARY=<file> -DSYMBOLS=<scratch file>
#         [-DSOURCE_TEXT=<text>] [-DEXPECT_COMPILER_SYMBOLS=ON]
#         -P check_no_compiler_symbols.cmake
#
# Fails if BINARY contains a symbol from the expression tree, its parser or the
# generators, or anywhere contains SOURCE_TEXT. With EXPECT_COMPILER_SYMBOLS it
# fails if either is missing, which shows on a binary that does parse at
# runtime that the pattern below recognises what it is looking for.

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
        "smd::(cl|kit)::|std::meta::|smd::cps::(parse_|count_nodes|expression|operand_count|literal_term|variable_term|perform_form|compile_|linear_plan|make_linear_plan|linear_instruction|trivial_|detail::(to_decimal|parse_|open_form|as_|is_|position_of|generate|find_demands|demand|place|plan_|tree_of|owned_step))"
)
list(LENGTH found count)

set(has_text FALSE)
if(DEFINED SOURCE_TEXT)
    file(READ "${BINARY}" bytes HEX)
    string(HEX "${SOURCE_TEXT}" text)
    string(FIND "${bytes}" "${text}" at)
    if(NOT at EQUAL -1)
        set(has_text TRUE)
    endif()
endif()

if(EXPECT_COMPILER_SYMBOLS)
    if(count EQUAL 0)
        message(FATAL_ERROR "expected compiler symbols in ${BINARY}")
    endif()
    if(DEFINED SOURCE_TEXT AND NOT has_text)
        message(FATAL_ERROR "expected '${SOURCE_TEXT}' in ${BINARY}")
    endif()
    message(STATUS "${count} compiler symbols, as expected")
    return()
endif()

if(NOT count EQUAL 0)
    list(JOIN found "\n" lines)
    message(FATAL_ERROR "compiler symbols in ${BINARY}:\n${lines}")
endif()
if(has_text)
    message(FATAL_ERROR "source text '${SOURCE_TEXT}' in ${BINARY}")
endif()
message(STATUS "no compiler symbols")
