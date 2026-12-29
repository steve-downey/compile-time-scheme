# Numeric tower: the float functions

Start in a new worktree, branch `cl-float-functions`, on top of `cl-value-printer`, the printer of values.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl` has floats, and prints them, but few of the functions of CLHS 12.2 that take them (DIV-0048 item 3).
This step adds them:

- FFLOOR, FCEILING, FTRUNCATE and FROUND, of one or two reals, with a float quotient as CLHS says;
- SQRT, EXP, LOG of one and two arguments, EXPT of a float base and power already working, SIN, COS, TAN, ASIN, ACOS, ATAN of one and two arguments, SINH, COSH, TANH, and their real results only;
- DECODE-FLOAT, INTEGER-DECODE-FLOAT, SCALE-FLOAT, FLOAT-SIGN, FLOAT-DIGITS, FLOAT-PRECISION and FLOAT-RADIX;
- the constants MOST-POSITIVE- and MOST-NEGATIVE-, LEAST-POSITIVE- and LEAST-NEGATIVE-, and the NORMALIZED forms, for SINGLE-FLOAT, DOUBLE-FLOAT, SHORT-FLOAT and LONG-FLOAT, with SINGLE-FLOAT-EPSILON, DOUBLE-FLOAT-EPSILON and their NEGATIVE forms, and PI;
- COERCE of a real to FLOAT, SINGLE-FLOAT, DOUBLE-FLOAT, SHORT-FLOAT and LONG-FLOAT, and of a rational to RATIONAL or INTEGER where that is the identity.

A result that would be complex, as SQRT or LOG of a negative number, is the same plain error EXPT gives today ("complex numbers are not implemented"), recorded in DIV-0048.

Demonstrate red before implementation; check semantic results against SBCL.
The corpus's expectations are integers and booleans, so a case compares a float with a float literal, prints it with PRIN1-TO-STRING, or converts it to an integer.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/floating.hpp`, `builtin.hpp`, `machine.hpp` and their tests
- `src/smd/cl/eval/print.hpp` only if a new constant's printing needs it
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver tests
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

Make additional required file scope concrete before editing it.

## Satisfied dependencies

Printer of values: architecture custom ID `03e668fd-9b7d-44eb-b30f-3b2da921b324` in `docs/compiler_architecture.org`, section "The printer of values".
Source anchors for that step's eventual post: the printer's walk, `eval/print.hpp`, `798b0921-6ac7-4630-b620-67834f3fcbdd`; the spellings, `d8ffd55e-4fba-463d-877b-065448f5a3b7`; FORMAT, `88584745-1ad4-4976-b4a3-e924e862a281`; the machine's printing builtins, `eval/machine.hpp`, `3638f518-4aa1-4847-8552-e1b12840d6d6`.
`float_power` in `eval/floating.hpp` already shows how a C++ `<cmath>` function is checked for overflow and underflow before a constant evaluation calls it; `compute_float` in `eval/builtin.hpp` is where float functions dispatch.

## Design obligations

Say which `<cmath>` functions GCC 16 folds in a constant evaluation, for float and double, and test it; a function that is not constexpr cannot be used, and its absence decides the design.
A constant evaluation folds a function correctly rounded and a run-time call uses the C library, so the two can differ in the last place, as DIV-0048 item 5 records for `pow`; say for which functions the corpus can still check a result exactly, and keep the others to comparisons that tolerate the last place.

Say how each function avoids a result GCC refuses in a constant evaluation: an overflow, a NaN, or a pole such as LOG of zero, which must signal `division-by-zero` as SBCL does.
FFLOOR and its relatives compute as FLOOR does for floats, and return a float quotient of the format contagion gives.
DECODE-FLOAT and its relatives read the float's bits, so they are exact; say how a subnormal decodes.

The constants have no symbols of their own until a program names them; say whether they are supplied as MOST-POSITIVE-FIXNUM is (DIV-0047), and how PRIN1-TO-STRING of each compares with SBCL's.
COERCE takes a type specifier; say which ones this step answers and what the others do, since sequence coercion is a later step.

Every answer an earlier step gave without an error must stay the same; DIV-0048 item 3 narrows with a dated note.
If new builtins are needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 229 names and 1,869 characters.
Measure the largest corpus slice's peak memory in Debug against `cl-value-printer`, and keep every slice under about 4 GB.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
