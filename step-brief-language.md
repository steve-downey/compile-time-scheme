# Language lane: sequence library, step one: lists

Start from `main` in a new worktree, branch `cl-list-sequences`, after the restarts step merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

The conditions-and-restarts lane is complete; the sequence library begins with the carrier `cl` already has, the list.
Strings and vectors wait for their own lanes, so this step's operations accept lists and diagnose any other sequence.

Add, on lists:

- EQUAL;
- FIRST through TENTH, REST, NTH, NTHCDR, LAST, LIST*, COPY-LIST and REVERSE;
- MEMBER, ASSOC and RASSOC, with `:test`, `:test-not` and `:key`;
- MAPCAR, MAPC, MAPCAN, MAPLIST and MAPL, over one or more lists, stopping at the shortest;
- REDUCE, with `:key`, `:from-end`, `:initial-value`, `:start` and `:end`;
- FIND, FIND-IF, POSITION, POSITION-IF, COUNT, COUNT-IF, REMOVE, REMOVE-IF, REMOVE-IF-NOT, with `:test`, `:key`, `:start`, `:end` and `:from-end` as each one's CLHS entry gives them.

An operation that calls a function the program passes it calls that function through the machine, without C++ recursion, so a function argument may signal, invoke a restart or exit nonlocally, and a long list costs machine steps, not C++ stack.
An argument that is not a proper list where one is required signals a `type-error`.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/builtin.hpp`, `machine.hpp`, `heap.hpp`, `condition.hpp` and their tests
- `src/smd/cl/macroexpand/expand.hpp` and its tests, only if an operation is better a host macro
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/machine.hpp` until it merges; `eval/value.hpp` should not need to change.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Restarts: architecture custom ID `2d47b774-93c0-4518-a237-a851b001014c`.
Source anchors for that step's eventual post:

- The restart value: `eval/value.hpp`, `65e44d17-06c5-4265-868a-f18e1d59bb9e`.
- The restart cluster frame: `eval/machine.hpp`, `cbb73754-a56b-4e20-941d-dbba1510e674`.
- Establishing, finding and invoking restarts, and CERROR: `eval/machine.hpp`, `2c79e906-b77e-4848-961f-1bbcb3e51faa`.
- RESTART-CASE and WITH-SIMPLE-RESTART: `macroexpand/expand.hpp`, `d6224306-79ce-4336-9790-cff4d33be2b5`.

Signaling and handlers, the first step of the same lane, merged as PR #97; its anchors are listed in that step's architecture section, `0ae7207b-08ef-4d69-900a-795d4eab0839`.

## Design obligations

Say how an operation that calls a Lisp function iterates: a machine frame per operation, one shared frame that steps a list, or Lisp source the expander or an installed prelude supplies.
Whichever it is, the iteration is a sequence of machine states, as the handler search is.

Every builtin's name is interned when the builtins are installed, and the tests run with 64-symbol tables that already hold 49 names after restarts.
Say how this step's forty or so names fit: installing a name only when a program mentions it, as condition type names are looked up, or enlarging the tables the tests use, with the constant-evaluation cost that brings.
Measure it: the corpus is checked at compile time a slice at a time because GCC keeps a whole translation unit's constant-evaluation memory, and a new table needs slice sizes that keep every slice under about 4 GB.

Say how keyword arguments to a builtin are parsed, and diagnose an unknown keyword or an odd count as `program-error`, as closures do.
Say whether EQUAL compares strings by content now, since strings are already values, and record what it does with conditions and restarts.
Record each deliberate limit, such as an operation left out or a keyword not supported, as a divergence that a test may pin.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
