# src/smd/cps/check_no_compiler_symbols.cmake                    -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# Usage:
#   cmake -DNM=<nm> -DBINARY=<file> -DSYMBOLS=<scratch file>
#         [-DSOURCE_TEXT=<text>] [-DCORE_RUNTIME=ON]
#         [-DEXPECT_COMPILER_SYMBOLS=ON] [-DFORM_ONLY=ON]
#         -P check_no_compiler_symbols.cmake
#
# Fails if BINARY contains a symbol from the expression tree, its parser, the
# continuation-passing form or the generators, or anywhere contains
# SOURCE_TEXT. With EXPECT_COMPILER_SYMBOLS it fails if either is missing,
# which shows on a binary that does parse at runtime that the pattern below
# recognises what it is looking for. FORM_ONLY shows it for the part of the
# pattern that is for the continuation-passing form.
#
# CORE_RUNTIME is for a program compiled from Common Lisp. It may contain the
# values, the heap and the builtins of `smd::cl::eval`, and what those use.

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
set(toy_compiler
    "smd::cps::(parse_|count_nodes|expression|operand_count|literal_term|variable_term|perform_form|compile_|linear_plan|make_linear_plan|linear_instruction|trivial_|detail::(to_decimal|parse_|open_form|as_|is_|position_of|generate|find_demands|demand|place|plan_|tree_of|owned_step))"
)
set(core_compiler
    "smd::cl::(reader|macroexpand|core|elaborator|conformance|printer)::|symbol_table|install_builtins|eval::(machine|limits)|foundation::(tagged_tree|tree_|fold_up|scan_down|node_f)|smd::cps::(core_(plan|step|instruction|capacity)|make_core_plan|elaborate|capacity_|diagnose_|first_unsupported|spell_supported|ends_instruction|detail::(core_|is_pure|can_signal|is_serious|applied_lambda|callee_|binds_|bound_|called_|literal_|lay_out|place_|unsupported|find_variable|global_value|signal_step|load_step|step_writer|write_|steps_of))"
)
# What makes a program's continuation-passing form and lays it out.
set(form_compiler
    "smd::cps::(cps_(form|expression|binding|end|entry|block|code|problem|rule)|cps_continuation([^_]|$)|(check|convert|describe|evaluate|print)_?(cps|core|form|to_cps)|describe|make_cps_|operand_roots|fold_expression|text_of|digits_of|called_by|required_entries|mark_entries|detail::(cps_(checker|converter|interpreter|layout|code)|growing_|laid_out|find_|lay_out_|constant_expression|operation_of|evaluation_order|print_node))"
)
# Without optimization GCC stores the value of a `constexpr` local of class
# type, and names it for the variable alone, as in `step.12`. A plan's steps
# can reach the executable that way, so no such constant is allowed.
set(local_constant " [rR] [a-z_]+\\.[0-9]+$")
if(CORE_RUNTIME)
    set(compiler
        "std::meta::|${toy_compiler}|${core_compiler}|${form_compiler}"
    )
else()
    set(compiler "std::meta::|${toy_compiler}|smd::(cl|kit)::")
endif()
if(FORM_ONLY)
    set(compiler "${form_compiler}")
endif()
file(STRINGS "${SYMBOLS}" found REGEX "${local_constant}|${compiler}")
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
