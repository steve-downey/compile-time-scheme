# Sequence library: MAP, COERCE and EQUALP

Start in a new worktree, branch `cl-map-and-coerce`, on top of `cl-float-functions`, the float functions.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

Lists, strings and vectors are all sequences, and the sequence functions take each of them, but the functions that build a sequence of a type a program names are absent (DIV-0043 item 7, DIV-0041).
This step adds them:

- MAP, with a result type of NIL, LIST, VECTOR, SIMPLE-VECTOR, STRING or SIMPLE-STRING, over any number of sequences of any of the three kinds, stopping at the shortest;
- MAP-INTO, which stores into an existing list, string or vector;
- COERCE between sequence types: a list, string or vector to LIST, VECTOR, SIMPLE-VECTOR, STRING, SIMPLE-STRING or SEQUENCE, and a string of length one or a symbol whose name has length one to CHARACTER;
- EQUALP, for numbers, characters, conses, strings and vectors, as CLHS defines it;
- TYPEP of LIST, CONS, NULL, SYMBOL, CHARACTER, STRING, SIMPLE-STRING, VECTOR, SIMPLE-VECTOR, ARRAY, SEQUENCE, FUNCTION and ATOM, and TYPE-OF of every value `cl` has.

COERCE already answers the number types and T (DIV-0048); every type specifier this step does not answer stays the plain error it is.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/builtin.hpp`, `machine.hpp`, `condition.hpp` for TYPEP, and their tests
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver tests
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

Make additional required file scope concrete before editing it.

## Satisfied dependencies

The float functions: architecture custom ID `f31e6369-7d94-467e-ab3c-bf0b92863694` in `docs/compiler_architecture.org`, section "The float functions".
Source anchors for that step's eventual post: the elementary functions' declarations, `eval/floating.hpp`, `c33128bb-b90a-4026-9025-816d9c1fbb1a`, and definitions, `0c98fb76-dc55-4aed-8d43-81e6a55d0c27`; LOG, the F rounding functions and decoding, `eval/builtin.hpp`, `55273e50-04d9-4e6e-ad25-0c5e163ffb84`; COERCE, `eval/machine.hpp`, `6fa39bec-06ce-4ea5-8226-863a84a1dd4c`.
The machine's walk over a sequence, `detail::k_walk` and `begin_walk` in `eval/machine.hpp`, is how a sequence function that calls a Lisp function iterates without C++ recursion; MAP calls one.
`numeric_typep` in `eval/builtin.hpp` and `condition_typep` in `eval/condition.hpp` are the two halves of TYPEP today, and `names_standard` in `eval/condition.hpp` reads a type specifier without interning it.

## Design obligations

Say how MAP walks several sequences of different kinds at once, and whether it extends `k_walk` or adds a frame; a walk over a vector copies its list today (DIV-0043 item 6), so say what MAP over vectors costs.
Say what MAP-INTO does when the result is longer or shorter than the shortest source, as CLHS says.

COERCE to a sequence type returns the object itself when it already has the type, as CLHS says, and a fresh sequence otherwise; say which, for each pair, and test the identity with EQ.
Say what COERCE of a vector of characters to STRING does when an element is not a character.

EQUALP compares numbers with `=`, characters ignoring case, and descends conses, strings and vectors; say how it avoids C++ recursion on a deep tree, as EQUAL does with `k_equal`.

TYPE-OF returns a type specifier; say which, for each kind of value, and how each compares with SBCL's, which returns compound specifiers such as `(INTEGER 0 4611686018427387903)` and `(SIMPLE-VECTOR 3)`.
Where `cl` returns a different specifier, record it, and say whether the corpus compares with SUBTYPEP-free tests instead.

Every answer an earlier step gave without an error must stay the same; DIV-0041, DIV-0043 and DIV-0048 narrow with dated notes.
If new builtins are needed, say whether the symbol tables grow; the builtins are 253 names and 2,038 characters, the unit tests' tables 384 entries and 3,072 characters.
Measure the largest corpus slice's peak memory in Debug against `cl-float-functions`.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
