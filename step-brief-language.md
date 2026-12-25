# Language lane: vectors, step one: simple vectors as values and as sequences

Start in a new worktree, branch `cl-vectors`, on top of `cl-string-sequences`, the sequence functions on strings.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

The reader has read `#(a b c)` since R3, and the elaborator and the datum converter still reject it: "vector literals are not yet executable", and DIV-0036 keeps vector backquote templates diagnosed until vectors execute.
The sequence functions take lists and strings, and DIV-0041 item 1 stays open for vectors.
This step makes a simple vector, of any element, a value and a sequence.

Add:

- a vector literal, `#(...)`, as data under QUOTE and as a self-evaluating form;
- VECTOR, VECTORP, SIMPLE-VECTOR-P, SVREF and AREF of one index;
- MAKE-ARRAY of one dimension, with `:initial-element` and `:initial-contents`;
- LENGTH, ELT, COPY-SEQ, REVERSE, NREVERSE and SUBSEQ of a vector;
- the sequence functions of the strings step on vectors: FIND, POSITION, COUNT, REMOVE and DELETE with their -IF and -IF-NOT forms, REDUCE, SOME, EVERY, NOTANY, NOTEVERY, SEARCH and MISMATCH;
- CONCATENATE with a result type of `vector` or `simple-vector`.

A function that returns a sequence returns a vector for a vector.
EQUAL compares vectors by identity, as ANSI says; EQUALP stays absent unless the step needs it.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `heap.hpp`, `builtin.hpp`, `machine.hpp` and their tests
- `src/smd/cl/elaborator/elaborate.hpp` and `src/smd/cl/macroexpand/datum_value.hpp`, for vector literals, and their tests
- `src/smd/cl/macroexpand/` backquote, only if this step takes vector templates; otherwise leave DIV-0036 open and say so
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/value.hpp` and `eval/machine.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

The sequence functions on strings: architecture custom ID in `docs/compiler_architecture.org`, section "Strings become sequences".
Source anchors for that step's eventual post:

- Spelling a string for a walk, CONCATENATE and the trims: `eval/machine.hpp`, `961789b3-830f-49ab-8c6e-925b01575539`.
- The SEARCH and MISMATCH frame: `eval/machine.hpp`, `f7088afc-fae0-407d-af63-54fb4b1584bf`.
- Its steps: `eval/machine.hpp`, `4b34ee34-c1b0-4d7a-a291-312a1ca2372f`.

DIV-0041 records what the list steps left out, with a dated note for strings.
DIV-0042 records what the strings lane left out; changing a string in place waits for SETF.
DIV-0036 records vector backquote templates.

## Design obligations

Decide how a vector is stored.
A string is an offset and a length into the heap's append-only character pool; say whether a vector is the same over a pool of values, and where that pool's capacity is stated, given that capacity is not part of a value type's identity (decision D14).
Say how adding a capacity to the heap reaches every heap and machine type that names one.

The walk visits a string by spelling it as a fresh list of its characters, and REMOVE of a string makes a string of the list it gathered.
Say whether a vector is walked the same way, and if not, why the difference earns a second path.

SETF is still absent, so no step can change a vector in place; say whether this step needs a way to, and record what stays out.
Say whether a vector literal is made once or at each evaluation, and how that agrees with DIV-0042 item 3 for strings.

Each new builtin's name is interned when the builtins are installed.
The tables are 256 entries and 2,048 characters for 165 names; say whether they grow, and measure the largest corpus slice's peak memory against `main`; keep every slice under about 4 GB.

Record each deliberate limit as a divergence that a test may pin.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
