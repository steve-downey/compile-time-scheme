# Language lane: strings and characters, step two: the sequence functions on strings

Start in a new worktree, branch `cl-string-sequences`, on top of `cl-strings`, executable characters and strings.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

The list steps built the sequence functions on lists only, and DIV-0041 item 1 records that a string given to one is a `type-error` naming `LIST`.
The first strings step made strings executable, and LENGTH and COPY-SEQ already take them.
This step makes a string a sequence to the rest of the library.

Extend to strings, with the same keywords they take on lists:

- FIND, POSITION and COUNT, and their -IF and -IF-NOT forms;
- REMOVE and DELETE, and their -IF and -IF-NOT forms, returning a string, with `:count`;
- REDUCE, SOME, EVERY, NOTANY and NOTEVERY;
- REVERSE, NREVERSE and SUBSEQ, returning a string.

Add, for lists and strings both:

- ELT;
- SEARCH and MISMATCH, with `:test`, `:test-not`, `:key`, `:from-end` and the four bounds;
- CONCATENATE with a result type of `string` or `list`;
- STRING-TRIM, STRING-LEFT-TRIM and STRING-RIGHT-TRIM, whose character bag may be a list or a string.

A sequence argument that is neither a list nor a string signals a `type-error` naming `SEQUENCE`.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/text.hpp`, `builtin.hpp`, `machine.hpp`, `heap.hpp` and their tests
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/value.hpp` and `eval/machine.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Executable characters and strings: architecture custom ID in `docs/compiler_architecture.org`, section "Characters and strings become executable".
Source anchors for that step's eventual post:

- The repertoire: `eval/text.hpp`, `ff3c3aac-5fa6-4288-8b69-15d1e201a5aa`.
- The six comparisons and `compare_text`: `eval/text.hpp`, `27ae2ce5-2800-41f8-b660-fc12495d3bf2`.
- The case conversions: `eval/text.hpp`, `80f68aa4-2e9a-459c-99bf-8857a2d0c767`.
- The character builtins that need no machine: `eval/builtin.hpp`, `b7287297-13b5-4a8b-890e-4662aed306aa`.
- String designators, keyword bounds and the string builtins on the machine: `eval/machine.hpp`, `b2972979-fc8c-4837-aee0-b436a39fcfe4`.

DIV-0041 records what the list steps left out, and DIV-0042 what the first strings step left out.
This step closes DIV-0041 item 1 for strings; vectors stay out until they have a carrier.

## Design obligations

Decide how the walk frame visits a string.
Its cursor is a list cell today; a string needs an index, and the frame must not grow a second copy of each walk.
Say whether the cursor becomes a sum of the two, or a string is walked by position through one interface both satisfy.

A function that returns a sequence returns one of its argument's type.
REMOVE on a string gathers characters, not cells; say where they are gathered, given that the string pool is append-only and a string's characters must be contiguous.
NREVERSE and DELETE may make a fresh string, as DELETE already copies a list.

SETF is still absent, so no step can change a string in place; say whether this step needs a way to, and if not, leave DIV-0042 item 2 open.

Each new builtin's name is interned when the builtins are installed.
The first strings step took the symbol tables to 256 entries and 2,048 characters for 158 names; say whether the tables grow again, and measure the largest corpus slice's peak memory against `main`; keep every slice under about 4 GB.

Record each deliberate limit as a divergence that a test may pin.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
