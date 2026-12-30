# Numeric tower: bignums

Start in a new worktree, branch `cl-bignums`, on top of `cl-numeric-policy`, integer arithmetic and the shared numeric policy.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl`'s integers are fixnums, C++ `int`s, and a result outside their range signals an `arithmetic-error` (DIV-0046, item 1).
ANSI integers have no bound, and SBCL makes a result outside the fixnum range a bignum.
This step adds bignums, as the numeric policy in `docs/compiler_architecture.org` describes them:

- a bignum value: a handle, an offset, a length and a sign, into a new heap pool of digits, as a string is a handle into the pool of characters;
- every integer function the previous step added, and `+`, `-` and `*`, give the right integer for any size of argument and result, and never signal for size;
- a result inside the fixnum range is always a fixnum, so an integer has one representation and EQL, EQUAL and `=` of two integers compare values;
- the reader's integer syntax outside the fixnum range, which it already keeps as a bignum datum, evaluates to the bignum;
- integers print in decimal, wherever the conformance driver or a test reads one back;
- TYPEP of BIGNUM, and of FIXNUM, which no longer holds of every integer;
- MOST-POSITIVE-FIXNUM and MOST-NEGATIVE-FIXNUM as constants.

Running out of the digit pool is a capacity failure, a plain machine error like running out of cells, not an `arithmetic-error`.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `heap.hpp`, `builtin.hpp`, `machine.hpp`, `condition.hpp` and their tests
- a new `src/smd/cl/eval/bignum.hpp` and its test, if the digit arithmetic is its own component
- `src/smd/cl/elaborator/elaborate.hpp`, which rejects a bignum literal today ("numeric tower literal is not yet executable"), and the core node a literal becomes
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/value.hpp`, `eval/heap.hpp` and `eval/machine.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Integer arithmetic and the shared numeric policy: architecture custom ID `7e614e55-bb28-4a30-a01c-760cad477fe2` in `docs/compiler_architecture.org`, section "The numeric policy and integer arithmetic".
Source anchors for that step's eventual post: the checked arithmetic and the four roundings, `eval/builtin.hpp`, `1ff49ac6-fc5b-4c9b-89db-bc86919ce612`; numeric TYPEP and the classification of an arithmetic failure, `eval/builtin.hpp`, `68f38180-f921-478c-8a50-bf9277209c72`; signaling an `arithmetic-error` with its operation and operands, `eval/machine.hpp`, `79ad3abc-f720-4987-8106-9ac17ff2a382`.

## Design obligations

Say what a digit is, how wide, and in what order a bignum's digits are stored, and how a result's digits are allocated when its size is known only after the arithmetic.
Say how a bignum that the heap no longer reaches is handled, given that the string pool never reclaims characters either.
Multiplication and division may be the schoolbook algorithms; say so, and state their cost in digits.

Keep the arithmetic free of undefined behaviour in a constant evaluation as well as at run time, as the previous step's checked fixnum arithmetic is.
A bignum computation must be a fold or a range algorithm over digits, not a raw loop (`docs/cpp-rules.md`).

Every answer the previous step gave without an error must stay the same; only the cases that signaled for size change, and DIV-0046's items 1, 3 and 4 close with dated notes.
State the corpus cases whose answers change from an error to an integer, and check each against SBCL.
Bignums wider than a test's limits will be hard to write as literals in a form of at most 8 children; build them by arithmetic where needed.

If new builtins are needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 204 names and 1,676 characters.
Measure the largest corpus slice's peak memory against `cl-numeric-policy`, and keep every slice under about 4 GB.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
