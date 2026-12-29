# Language lane: strings and characters, step one: executable characters and strings

Start from `main` in a new worktree, branch `cl-strings`, after the rest of the list library merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

The reader has read `#\a` and `"text"` since R3, and the evaluator has carried them as values since R5: `value_character` holds one `char`, and `value_string` is a run of characters in the heap's string pool.
Nothing but EQUAL does anything with them.
This step makes them executable, on the representation they have, and decides what that representation must become.

Add:

- the type predicates CHARACTERP and STRINGP, and STRING-designator conversion with STRING;
- CHAR-CODE, CODE-CHAR, CHAR-UPCASE, CHAR-DOWNCASE, UPPER-CASE-P, LOWER-CASE-P, ALPHA-CHAR-P, DIGIT-CHAR-P and ALPHANUMERICP;
- CHAR=, CHAR/=, CHAR<, CHAR>, CHAR<=, CHAR>= and their case-insensitive forms CHAR-EQUAL and its relatives, each taking one or more characters;
- CHAR and SCHAR on strings, and LENGTH of a string;
- STRING=, STRING/=, STRING<, STRING>, STRING<=, STRING>= and STRING-EQUAL with its relatives, with `:start1`, `:end1`, `:start2` and `:end2`, returning a mismatch index where ANSI says so;
- MAKE-STRING, COPY-SEQ of a string, STRING-UPCASE, STRING-DOWNCASE and STRING-CAPITALIZE, with `:start` and `:end`;
- EQL on characters, which compares them by code.

A string argument that is not a string signals a `type-error` naming `STRING`; a character argument that is not one names `CHARACTER`.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `builtin.hpp`, `machine.hpp`, `heap.hpp` and their tests
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/value.hpp` and `eval/machine.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

The rest of the list library: architecture custom ID `b56cc2d3-4825-4c7e-b857-ecb2393bc35a`.
Source anchors for that step's eventual post:

- The sort, set and SUBST frames: `eval/machine.hpp`, `3ec7e868-aefd-4d8b-a3b1-e6db8c143382`.
- Their definitions: `eval/machine.hpp`, `1edb9e79-cf1d-4f78-ad0a-021aff061d9e`.
- The walk frame, now with `:count`: `eval/machine.hpp`, `5acd5a4f-00b4-4dc8-aaad-487611696802`.
- The list operations that call nothing, NCONC through PAIRLIS and COPY-TREE's scan: `eval/builtin.hpp`, `bf37e5a5-9c27-4beb-90e2-d56317f2754e`.

DIV-0041 records what the list steps left out; item 1, lists as the only sequences, stays open until strings and vectors are sequences, which is not this step.

## Design obligations

Decide the character repertoire.
`value_character` holds a `char`; say whether `cl` stays with the 8-bit codes it can read, or widens the type, and what CHAR-CODE-LIMIT is.
Case conversion and the predicates must agree with SBCL on the repertoire chosen.

Decide string identity and mutation.
Two string literals with the same text are distinct objects in ANSI, and a string made by MAKE-STRING or COPY-SEQ is fresh.
The string pool is append-only today; say whether a string's characters can change in place, and if they cannot, record SETF of CHAR as a divergence that a test may pin, since `cl` has no SETF yet.
A string is not a value parameterised on its capacity (decision D14); its storage is the heap's.

Each new builtin's name is interned when the builtins are installed.
The list steps took the symbol tables to 192 entries and 1,536 characters and made installation linear on a fresh table; this step adds about forty names.
Say whether the tables grow again, and measure the largest corpus slice's peak memory against `main`; keep every slice under about 4 GB.

Record each deliberate limit as a divergence that a test may pin.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
