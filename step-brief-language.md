# Numeric tower: floats

Start in a new worktree, branch `cl-floats`, on top of `cl-integer-functions`, the integer functions of CLHS 12.2.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl`'s rationals are complete, and floats are the last numeric type the numeric policy names.
This step adds them:

- SINGLE-FLOAT and DOUBLE-FLOAT as values, with SHORT-FLOAT the same type as SINGLE-FLOAT and LONG-FLOAT the same as DOUBLE-FLOAT, as CLHS 12.1.4.1.1 allows;
- float literals in code, quoted data and macros, read in the format their exponent marker names and in SINGLE-FLOAT when it names none, each the float nearest its decimal value;
- float contagion in every numeric function that takes reals (CLHS 12.1.4.1): a rational and a float give a float, and two floats the wider format;
- comparison of a rational with a float by their exact values, as CLHS 12.1.4.1 requires, so `=` is transitive;
- FLOAT, FLOATP, and RATIONAL and RATIONALIZE of a float, RATIONAL exactly;
- FLOOR, CEILING, TRUNCATE, ROUND, MOD and REM of floats, EXPT with a float base or power, and the rest of EXPT that DIV-0046 records as a type error;
- EQL of floats: the same format and the same representation, so `(eql 0.0 -0.0)` is false;
- TYPEP of FLOAT, SINGLE-FLOAT, DOUBLE-FLOAT, SHORT-FLOAT and LONG-FLOAT;
- a float result that overflows, or an operation that is invalid, signals `floating-point-overflow` or `floating-point-invalid-operation`, and a float divided by zero `division-by-zero`, as SBCL's default traps do; no infinity or NaN ever becomes a value.

Printing a float waits for a printer of values, as printing in another radix does; say so in DIV-0046 rather than adding one here.

Demonstrate red before implementation; check semantic results against SBCL.
The corpus's expectations are integers and booleans, so a case compares a float with a float literal or converts it to an integer.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `bignum.hpp`, `rational.hpp`, a new float component in `src/smd/cl/eval/` if one is needed, `builtin.hpp`, `machine.hpp`, `condition.hpp`, and their tests
- `src/smd/cl/core/ast.hpp` and `src/smd/cl/elaborator/elaborate.hpp`, which reject float literals today ("numeric tower literal is not yet executable"), and their tests
- `src/smd/cl/macroexpand/datum_value.hpp` and its test
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver tests
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

Make additional required file scope concrete before editing it.

## Satisfied dependencies

Integer functions: architecture custom ID `75cc1685-5dae-487c-b499-aaca6a63cb9f` in `docs/compiler_architecture.org`, section "Integer functions".
Source anchor for that step's eventual post: the bit, shift, square-root and power functions, `eval/bignum.hpp`, `dbd7d2c5-e3b1-4ed2-b376-8c963b84d371`.
`rational` in `eval/rational.hpp` computes exactly with integers of any size, and `integer_length` and `arithmetic_shift` in `eval/bignum.hpp` give a rational's binary size and scale it by powers of two.

## Design obligations

Say how a float is a value: a `float` and a `double` as immediates need no heap, but the value type then holds a `double`; say what that costs `value`'s size and the compile memory of every corpus slice.
Every conversion to a float rounds to nearest, ties to even, once: from a literal's decimal spelling, from a ratio of bignums, and from a float of the other format.
A literal goes through its exact rational, not through C++'s parsing of decimal text, and the conversion is computed with `rational`, `integer_length` and `arithmetic_shift`, so it is the same in a constant evaluation and at run time.
RATIONAL of a float is exact: its significand and exponent, read with `std::bit_cast`.

The three evaluators must agree.
Say which GCC options affect float arithmetic here, `-ffp-contract` above all, which under `-std=gnu++26` lets the optimizer fuse a multiply and an add; the constant evaluator never does, so `-O3` could round differently from a `static_assert`.
Pin the choice in CMake if it needs pinning, and test a case that would catch fusion.

A constant evaluation cannot trap, and an infinity or a NaN may be a C++ result there.
Check each float result before it becomes a value, and signal the condition SBCL signals for it.
Comparison of a rational and a float is exact: compare the float's exact rational, never the rational rounded to a float.

The numeric policy's dispatch puts each argument's kind first; say where floats enter it without slowing the fixnum fast path.
Each iteration is a fold, a range algorithm or the trampoline, not a raw loop (`docs/cpp-rules.md`).
Every answer an earlier step gave without an error must stay the same, and DIV-0046's items 5 and 6 narrow with a dated note.

If new builtins are needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 223 names and 1,807 characters.
Measure the largest corpus slice's peak memory in Debug against `cl-integer-functions`, and keep every slice under about 4 GB.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
