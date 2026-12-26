# Language lane: places and SETF, step two: the macros that read and write a place

Start in a new worktree, branch `cl-place-macros`, on top of `cl-setf`, SETF of the built-in places.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl` has SETF of a variable and of CAR, CDR, FIRST through TENTH, REST, NTH, ELT, SVREF, AREF, CHAR and SCHAR.
DIV-0044 item 2 records that the macros that read a place and then write it are absent.
This step adds them, over the same places:

- INCF and DECF, with an optional delta;
- PUSH and POP;
- PSETF, which stores every pair after evaluating all of them;
- ROTATEF and SHIFTF.

Each subform of a place is evaluated once, left to right, as ANSI 5.1.1.1 says: `(incf (svref v (f)))` calls `f` once, though it both reads and writes the element.
PUSHNEW and DEFINE-MODIFY-MACRO are later work unless the step needs one of them.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/macroexpand/expand.hpp` and its test, for the macros
- `src/smd/cl/eval/builtin.hpp`, `machine.hpp` and their tests, only if a place needs a reading or storing builtin it lacks
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/machine.hpp` and `macroexpand/expand.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

SETF of the built-in places: architecture custom ID in `docs/compiler_architecture.org`, section "SETF: storing forms that call functions".
Source anchors for that step's eventual post:

- SETF's expansion: `macroexpand/expand.hpp`, `7c8067c3-ba7d-452e-97b7-ce4b7eea7d8a`.
- The store builtins: `eval/builtin.hpp`, `3dd07104-488b-4cb6-ab1f-9819d0a081a7`.
- Storing a string's character: `eval/heap.hpp`, `72b9271c-0092-4d72-80d0-5ea54d76a317`.

DIV-0044 records what SETF leaves out; DIV-0042 and DIV-0043 each have a note saying strings and vectors can now change.

## Design obligations

SETF needed no temporaries, because each place became a single call whose arguments are evaluated in order.
A macro that reads a place and then writes it evaluates the place's arguments once and uses them twice, so it has to bind them.
Decide the shape of that: whether to introduce a setf expansion in ANSI's sense (temporaries, their values, a store variable, a storing form and a reading form) inside the expander, or something smaller that covers the places `cl` has.
Say how the temporaries are named; they must be fresh uninterned symbols, as OR's temporary is, so the expansion captures no name of the program's (DIV-0006).

A list place's storing form today is `(car (rplaca cell object))`.
Say whether that stays, or whether a place's reading and storing forms are rebuilt around the cell once it is bound to a temporary.

INCF and DECF add with `+` and `-`, which today take fixnums only; say what happens on overflow, and do not widen the numeric lane.
PUSH and POP build and take conses; say what POP returns from an empty place.
ROTATEF and SHIFTF of a single place, or of none, follow ANSI; check SBCL for each.

The expansions are larger than SETF's, and each binding is a LET.
Measure the largest corpus slice's peak memory against `cl-setf`, and keep every slice under about 4 GB.
If a new builtin is needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 175 names and 1,475 characters.

Record each deliberate limit as a divergence that a test may pin, and append a dated note to DIV-0044 for what this step closes.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
