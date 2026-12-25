# Language lane: places and SETF, step one: SETF of the built-in places

Start in a new worktree, branch `cl-setf`, on top of `cl-vectors`, simple vectors as values and as sequences.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl` has SETQ, RPLACA and RPLACD, and nothing else that changes an object.
DIV-0042 item 2 keeps strings unchanging and DIV-0043 item 2 keeps vectors unchanging, both until SETF.
This step adds SETF of the places the standard defines on the objects `cl` has.

Add SETF of:

- a variable, lexical or special, as SETQ;
- CAR, CDR, FIRST through TENTH, REST and NTH;
- SVREF and AREF of one index;
- CHAR and SCHAR;
- ELT of a list, a string or a vector.

SETF takes any even number of arguments, assigns each pair in turn, and returns the last value assigned, or `nil` with none.
Each subform of a place is evaluated once, left to right, before the new value, as ANSI 5.1.1.1 says.

Add PSETF only if it falls out of the same expansion; otherwise record it as absent.
INCF, DECF, PUSH and POP are a later step unless the step needs one of them.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/macroexpand/expand.hpp` and its test, for SETF as a host macro
- `src/smd/cl/eval/heap.hpp`, `builtin.hpp`, `machine.hpp` and their tests, for the operations that store into a string or a vector
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/machine.hpp` and `macroexpand/expand.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Simple vectors as values and as sequences: architecture custom ID in `docs/compiler_architecture.org`, section "Vectors: a header cell over a list of elements".
Source anchors for that step's eventual post:

- The vector's header cell and its list: `eval/heap.hpp`, `06633b1c-9134-489b-b099-e87ca33d30d3`.
- Reading and making vectors in the builtins: `eval/builtin.hpp`, `d69a301a-9c24-4fe1-85e6-fb8db1eb2121`.
- MAKE-ARRAY: `eval/machine.hpp`, `f554b795-8760-42c6-bd11-e787330836a8`.

DIV-0042 records that strings do not change; DIV-0043 records that vectors do not.
DIV-0036 is closed: a backquote template may be a vector.

## Design obligations

Decide what SETF of a place expands to.
ANSI names setf functions such as `(setf car)`, and `cl` has no function names that are lists; say whether the expansion calls RPLACA and internal store builtins directly, and whether a program can see those builtins, as it can see `%HANDLER-BIND`.
Say how an expansion evaluates a place's subforms once and in order, and how it names the temporaries it binds without capturing the program's names (DIV-0006).

A string is a run of characters in the heap's append-only pool, and a vector is a header cell over a list of its elements.
Say how a store reaches a string's character and a vector's element, and whether either representation changes.
A vector literal and a string literal are made fresh at each evaluation (DIV-0042 item 3, DIV-0043 item 3); say whether storing into a literal is an error, as ANSI makes it undefined, or allowed.

NREVERSE and DELETE of a string or vector make a fresh one; say whether they should now work in place, and leave them as they are if nothing requires the change.

Each new builtin's name is interned when the builtins are installed.
The tables are 256 entries and 2,048 characters for 171 names and 1,439 characters; say whether they grow, and measure the largest corpus slice's peak memory against `main`; keep every slice under about 4 GB.

Record each deliberate limit as a divergence that a test may pin, and append dated notes to DIV-0042 and DIV-0043 for what this step closes.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
