# src/smd/cps/check_instantiation_count.cmake                    -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# Usage:
#   cmake -DNM=<nm> -DBINARY=<file> -DSYMBOLS=<scratch file>
#         -DEXPECTED=<count> -P check_instantiation_count.cmake
#
# Fails unless BINARY defines the first instruction of a compiled program
# exactly EXPECTED times. There is one for each type of receiver the program
# was connected to.

execute_process(
    COMMAND "${NM}" -C --defined-only "${BINARY}"
    OUTPUT_FILE "${SYMBOLS}"
    ERROR_VARIABLE errors
    RESULT_VARIABLE status
)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "${NM} failed on ${BINARY}: ${errors}")
endif()

file(
    STRINGS "${SYMBOLS}"
    found
    REGEX " int smd::cps::linear_state<.*>::run_one<0>\\("
)
list(LENGTH found count)
if(NOT count EQUAL EXPECTED)
    list(JOIN found "\n" lines)
    message(
        FATAL_ERROR
        "the program is instantiated ${count} times in ${BINARY}, not ${EXPECTED}:\n${lines}"
    )
endif()
message(STATUS "instantiated ${count} times, as expected")
