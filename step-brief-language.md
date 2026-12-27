# Numeric tower: integer arithmetic and the shared numeric policy

Start in a new worktree, branch `cl-numeric-policy`, on top of `cl-destructive-sequences`, the sequence functions that change a sequence in place.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl` has one kind of number, a fixnum held in a C++ `int`, and six numeric builtins: `+`, `-`, `*`, `=`, `<` and `>`.
DIV-0045 records that `+`, `-` and `*` overflow `int` unchecked, a defect.
The plan's numeric tower lane asks that the representation and the cross-type arithmetic and equality policy be fixed before float, ratio and bignum each get a step of their own.
This step fixes that policy, closes DIV-0045, and completes integer arithmetic on fixnums:

- the policy, written in `docs/compiler_architecture.org`: which numeric types exist and in what order they arrive, how an operation on two types chooses its result type (CLHS 12.1.4.1 contagion), how `=`, EQL, EQUAL and EQUALP compare numbers of different types, and what an operation does with a result its types cannot hold;
- `+`, `-` and `*` signal an error for a result outside the fixnum range, or produce the right integer if this step chooses to add bignums; say which, and why;
- `/=`, `<=`, `>=`, `1+`, `1-`, ABS, MIN, MAX, ZEROP, PLUSP, MINUSP, EVENP, ODDP, NUMBERP, INTEGERP and the type names they need for TYPEP;
- FLOOR, CEILING, TRUNCATE and ROUND of integers, with their two values, and MOD and REM;
- `/` of integers only where this step can give ANSI's answer; say what it does for a quotient that is not an integer before ratios exist.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `builtin.hpp`, `machine.hpp`, `condition.hpp` and their tests
- `src/smd/cl/reader/` only if a numeric spelling must change, named before editing
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/value.hpp` and `eval/machine.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

The sequence functions that change a sequence in place: architecture custom ID `9e8e5924-f811-4d85-a02e-83c882d480a6` in `docs/compiler_architecture.org`, section "Sequence functions that change a sequence in place".
Source anchors for that step's eventual post: FILL, REPLACE and the case conversions in place, `eval/machine.hpp`, `8b8be8a2-3457-4e5b-af6f-8e50ceb7e097`; `store_elements`, `eval/builtin.hpp`, `3dd07104-488b-4cb6-ab1f-9819d0a081a7`.

Multiple values exist, so FLOOR and its relatives can return two values.
Conditions exist, so an arithmetic error can be an `arithmetic-error` or a `division-by-zero` with its operation and operands, if the step adds those condition types.

## Design obligations

Say how `value_fixnum` relates to ANSI's fixnum: its range, MOST-POSITIVE-FIXNUM and MOST-NEGATIVE-FIXNUM, and whether a wider integer arrives in this step or the bignum step.
Detect overflow without undefined behaviour, in a constant evaluation as well as at run time: `std::ckd_add` and its relatives, or arithmetic in a wider type, checked before narrowing.
A result out of range must not be a compile failure in a constant evaluation; it is an error the program can handle, or the right integer.

Fix the contagion and equality rules for the types the later steps add, even though only integers exist after this one, so that the float, ratio and bignum steps each implement a stated rule and change no earlier answer.
Say where a later type's value lives, given that no runtime value type may be parameterised on a capacity (decision D14).

Division by zero signals `division-by-zero`, which is an `arithmetic-error`; say whether this step adds those types to `eval/condition.hpp`, and record any it does not as a divergence.

If new builtins are needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 180 names and 1,534 characters.
Measure the largest corpus slice's peak memory against `cl-destructive-sequences`, and keep every slice under about 4 GB.

Close DIV-0045 with a dated note, and record each deliberate limit as a divergence that a test may pin.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
