# Numeric tower: the integer functions

Start in a new worktree, branch `cl-integer-functions`, on top of `cl-ratios`, ratios in lowest terms.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl`'s rationals are complete as values, but the integer functions of CLHS 12.2 that DIV-0046 lists as absent (item 6) are still missing.
This step adds them, for integers of any size and, where ANSI allows, for rationals:

- GCD and LCM of any number of integers, with `(gcd)` 0 and `(lcm)` 1, and results that are never negative;
- ISQRT of a non-negative integer;
- EXPT of a rational base and an integer power, exact: a negative power gives the reciprocal, `(expt 0 0)` is 1, and zero to a negative power signals `division-by-zero`;
- SIGNUM of a rational;
- the bit functions on integers as two's complement of infinite width, as CLHS 12.1.1.3.1 describes: LOGAND, LOGIOR, LOGXOR, LOGEQV of any number of integers, LOGNOT, ASH, INTEGER-LENGTH, LOGCOUNT and LOGBITP;
- TYPEP of the integer types these make useful, such as BIT and UNSIGNED-BYTE, if they cost no compound type specifiers.

Printing an integer in another radix waits for a printer of values; if `cl` has none when this step starts, say so in DIV-0046 rather than adding one here.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/bignum.hpp`, `rational.hpp`, `builtin.hpp`, `machine.hpp` and their tests
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver tests
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

No value type changes, so `eval/value.hpp` and `eval/heap.hpp` are out of scope.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Ratios: architecture custom ID `77824180-9315-42e5-b195-a1f9fef12c75` in `docs/compiler_architecture.org`, section "Ratios".
Source anchors for that step's eventual post: the `rational` arithmetic, `eval/rational.hpp`, `533f28cf-8855-4d64-b5ff-25ed669800cc`; interning a ratio, `eval/heap.hpp`, `45139e57-0d96-4334-b48d-167721ac2c9c`.
`gcd` of two integers of any size already exists in `eval/rational.hpp`, with a 64-bit path.

## Design obligations

A bignum is a sign and a magnitude, and the bit functions are defined on two's complement.
Say how each one is computed from sign and magnitude without materializing an infinite sign extension, and keep it free of undefined behaviour in a constant evaluation as well as at run time.
ASH of a large positive shift grows the result; say what bounds it, and diagnose a result the digit pool cannot hold as the capacity failure it is.
EXPT of a large power can be very large; compute it by repeated squaring, and say how its cost and its result are bounded.
Each iteration is a fold, a range algorithm or the trampoline, not a raw loop (`docs/cpp-rules.md`).

Every answer an earlier step gave without an error must stay the same, and DIV-0046's item 6 closes, or narrows, with a dated note.
A non-integer argument where ANSI requires an integer signals a `type-error` naming INTEGER, as EVENP does.

If new builtins are needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 209 names and 1,724 characters.
Measure the largest corpus slice's peak memory in Debug against `cl-ratios`, and keep every slice under about 4 GB.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
