# Streams: string output streams

Start in a new worktree, branch `cl-string-streams`, from `main` once `cl-map-and-coerce` merges, or on top of it if it has not.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

The printer writes only into a fresh string, because `cl` has no stream (DIV-0049 item 1).
This step adds the string output stream and the functions that write to one:

- MAKE-STRING-OUTPUT-STREAM and GET-OUTPUT-STREAM-STRING, which returns the text written since the last call and empties the stream;
- WITH-OUTPUT-TO-STRING, without a string argument, and WITH-OUTPUT-TO-STRING's body returning the text;
- WRITE-STRING, WRITE-CHAR, WRITE-LINE, TERPRI and FRESH-LINE, PRIN1, PRINC, PRINT and WRITE with `:stream`, each to a stream argument;
- FORMAT with a stream as its destination, returning NIL;
- STREAMP, OUTPUT-STREAM-P, and TYPEP and TYPE-OF of STREAM and STRING-STREAM.

A destination of T, or no stream argument, means `*standard-output*`; say what it is in a `cl` program, which has no terminal, and whether it can be bound to a string stream with LET so that a program's printing can be collected and tested.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `heap.hpp`, `print.hpp`, `builtin.hpp`, `machine.hpp`, `condition.hpp` for TYPEP, and their tests
- `src/smd/cl/elaborator/` only if WITH-OUTPUT-TO-STRING cannot be a macro over the functions above; say why first
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver tests
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

Make additional required file scope concrete before editing it.

## Satisfied dependencies

MAP, COERCE and EQUALP: architecture custom ID `3ed17d68-9f07-4cfa-8f08-767767c12076` in `docs/compiler_architecture.org`, section "MAP, COERCE and EQUALP".
Source anchors for that step's eventual post: naming a type, TYPEP and TYPE-OF of every value, `eval/builtin.hpp`, `2a2be073-ab85-4dbd-b7dd-de4092adb429`; COERCE to a sequence, MAP and MAP-INTO, `eval/machine.hpp`, `db64c13b-6c34-41f8-851d-2959b9ff7ece`.
The printer of values, section "The printer of values", custom ID `03e668fd-9b7d-44eb-b30f-3b2da921b324`, writes a value's text into the string pool; a stream needs that text appended to text already written, without copying all of it on each call.
`object_typep` and `type_name_of` in `eval/builtin.hpp` are where a new kind of value gains its TYPEP and TYPE-OF answers.

## Design obligations

A stream is the first value whose state changes behind a reference that is not a cons, a string or a vector; say how it is represented in `value`, where its text lives, and how a string's text grows without copying on each write, or what each write costs if it does copy.
Say what GET-OUTPUT-STREAM-STRING returns: a fresh string each call, as CLHS says, and test that with EQ.

FRESH-LINE needs to know whether the stream is at the start of a line; say where that is kept.
FORMAT's `~&` already means fresh-line for a fresh string; say how it reads the stream's state when the destination is a stream.

Say what `*standard-output*` is, and what writing to it does in a compile-time evaluation and in the runtime program.
Say whether WITH-OUTPUT-TO-STRING closes its stream on a non-local exit, and what a write to a closed stream signals.

Every answer an earlier step gave without an error must stay the same; DIV-0049 narrows with a dated note.
If new builtins are needed, say whether the symbol tables grow; the builtins are 257 names and 2,062 characters, the unit tests' tables 384 entries and 3,072 characters.
Measure the largest corpus slice's peak memory in Debug against `cl-map-and-coerce`.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
