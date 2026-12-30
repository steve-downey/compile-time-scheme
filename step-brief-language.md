# Numeric tower: ratios

Start in a new worktree, branch `cl-ratios`, on top of `cl-bignums`, integers of any size.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl`'s numbers are integers, and `/` of integers signals an `arithmetic-error` when the quotient is not an integer (DIV-0046, item 2).
ANSI makes that quotient a ratio, and SBCL does.
This step adds ratios, as the numeric policy in `docs/compiler_architecture.org` describes them:

- a ratio value: a handle to a cons cell of the heap that holds its numerator and its denominator, as a condition is a handle to the cell that holds its slots;
- a ratio is always in lowest terms with a positive denominator, and one whose denominator would be 1 is an integer instead, so a rational has one representation;
- `/` gives the exact quotient of any rationals, and `/` of one argument its reciprocal;
- `+`, `-`, `*`, the comparisons, MIN, MAX, ABS, the predicates that make sense for rationals, and FLOOR, CEILING, TRUNCATE, ROUND, MOD and REM take ratios, with the rational contagion the policy states;
- NUMERATOR, DENOMINATOR and RATIONALP, and RATIONAL and RATIONALIZE of a rational;
- the reader's ratio syntax, which it already keeps as a tower datum, evaluates to the ratio, in code, quoted data and macro arguments and expansions;
- EQL of two ratios compares values, as it does for bignums;
- TYPEP of RATIO, and RATIONAL and REAL, which now hold of ratios too.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `heap.hpp`, `bignum.hpp`, `builtin.hpp`, `machine.hpp`, `condition.hpp` and their tests
- `src/smd/cl/elaborator/elaborate.hpp` and `src/smd/cl/core/ast.hpp`, for the ratio literal, and `src/smd/cl/macroexpand/datum_value.hpp`, for ratios in macro data
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver tests
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/value.hpp`, `eval/heap.hpp` and `eval/machine.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Bignums: architecture custom ID `82ffc24a-716b-44b6-a09d-91cff10172d5` in `docs/compiler_architecture.org`, section "Bignums".
Source anchors for that step's eventual post: the `bignum` arithmetic, `eval/bignum.hpp`, `091f9998-f84e-483a-8650-20db27bdfe07`; interning a bignum in the digit pool, `eval/heap.hpp`, `7275ce28-d649-4f0b-9f5c-c084d6ba6b38`; the integer path of the numeric builtins, `eval/builtin.hpp`, `d9f29b5e-fcb0-4f9a-8071-dee5f907d22f`.

## Design obligations

Say how a ratio's numerator and denominator are stored, given that each is an integer of any size, and how EQL of two ratios compares values when a ratio is a cell, whose identity is its own: interning, as bignums do, or a comparison that reads the cells.
If EQL stops being a comparison of handles for some values, every function that compares with EQL must follow; name them, and test the ones that change.
Reduction to lowest terms needs GCD of integers of any size; say how it is computed, and its cost in digits.
Keep the arithmetic free of undefined behaviour in a constant evaluation as well as at run time, and a fold or a range algorithm, not a raw loop (`docs/cpp-rules.md`).

Every answer an earlier step gave without an error must stay the same; only `/` of integers whose quotient is not an integer changes, and DIV-0046's item 2 closes with a dated note.
State the corpus cases whose answers change, and check each against SBCL.
FLOOR and its relatives of a ratio return an integer quotient and a rational remainder.

If new builtins are needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 206 names and 1,716 characters.
Measure the largest corpus slice's peak memory against `cl-bignums`, and keep every slice under about 4 GB.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
