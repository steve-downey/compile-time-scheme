# Language lane: sequence library, step two: the rest of the list library

Start from `main` in a new worktree, branch `cl-list-library`, after the list-operations step merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

The first step gave `cl` thirty-six list functions and one machine frame, `detail::k_walk`, that calls a program's function one element at a time.
This step adds the list functions it left out, on the same frame where they call a function, and keeps lists the only sequence.

Add, on lists:

- `:count` on REMOVE and its -IF forms, where `:from-end` now matters;
- FIND-IF-NOT, POSITION-IF-NOT, COUNT-IF-NOT, MEMBER-IF, MEMBER-IF-NOT, ASSOC-IF, ASSOC-IF-NOT, RASSOC-IF and RASSOC-IF-NOT;
- SOME, EVERY, NOTANY and NOTEVERY, over one or more lists;
- MAPCON;
- NCONC, NREVERSE, DELETE, DELETE-IF and DELETE-IF-NOT, which may reuse their argument's cells, and RPLACA and RPLACD;
- SUBSEQ, COPY-TREE, ACONS, PAIRLIS and SUBST;
- SORT and STABLE-SORT on lists, with `:key`;
- UNION, INTERSECTION, SET-DIFFERENCE, ADJOIN and SUBSETP, with `:test`, `:test-not` and `:key`.

Every function that calls a function the program passes it does so through the machine, as the first step's do.
A list argument that is not a proper list signals a `type-error`, as in the first step.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/builtin.hpp`, `machine.hpp`, `heap.hpp` and their tests
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/machine.hpp` until it merges; `eval/value.hpp` should not need to change.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

List operations: architecture custom ID `c87c6e63-b6b8-45a0-9357-ecb72507ed2b`.
Source anchors for that step's eventual post:

- The list accessors and copiers: `eval/builtin.hpp`, `bf37e5a5-9c27-4beb-90e2-d56317f2754e`.
- EQUAL's frame: `eval/machine.hpp`, `6cd3e3bf-e634-40d2-9abf-d774e9da0719`.
- The walk frame: `eval/machine.hpp`, `5acd5a4f-00b4-4dc8-aaad-487611696802`.
- EQUAL's comparison, keyword reading and the walk itself: `eval/machine.hpp`, `58150ba5-295f-4242-88c5-40eab9ac3fa4`.

DIV-0041 records what the first step left out; this step closes its items 2 and 3 and appends a dated note saying so.

## Design obligations

Say how SORT calls its predicate through the machine: a merge sort over list cells is a sequence of comparisons, each a machine state, and its working storage is either cells it reuses or a capacity the machine diagnoses.
Say what the destructive functions reuse and what they copy, and whether `cl` makes the reuse ANSI permits or always copies.

Every builtin's name is interned when the builtins are installed, and interning grows with the square of the number of names.
The first step raised the symbol tables to 128 entries and 1,024 characters, and raised GCC's `-fconstexpr-ops-limit` for `src/smd/cl/` to 134217728 because 82 names cost a compile-time program about 2.9M operations to install.
This step adds about forty more names, past 128.
Decide how they fit: install a builtin on first lookup, make interning cheaper, or raise the tables and the limit again, and measure each choice's operation count and peak memory.
The corpus is checked at compile time a slice at a time; keep every slice under about 4 GB.

Record each deliberate limit as a divergence that a test may pin.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
