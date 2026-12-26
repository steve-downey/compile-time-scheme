# Sequence library: the functions that change a sequence in place

Start in a new worktree, branch `cl-destructive-sequences`, on top of `cl-place-macros`, the macros that read and write a place.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

Strings and vectors can change through SETF, but no function changes a sequence's elements in place.
DIV-0044 item 2 and its 2026-12-25 note record what is absent, and item 6 records that NREVERSE and DELETE of a string or a vector make a fresh one.
This step adds, over lists, strings and simple vectors:

- FILL and REPLACE, with `:start` and `:end`, and REPLACE's `:start1`, `:end1`, `:start2` and `:end2`;
- NSTRING-UPCASE, NSTRING-DOWNCASE and NSTRING-CAPITALIZE, with `:start` and `:end`;
- SORT and STABLE-SORT of a string or a vector, which today signal a `type-error` naming `LIST` (DIV-0043 item 4);
- PUSHNEW, over the places PUSH takes, with ADJOIN's `:test`, `:test-not` and `:key`.

Decide whether NREVERSE and DELETE of a string or a vector work in place in this step; ANSI allows either, so say which and why.
DEFINE-MODIFY-MACRO is later work unless the step needs it.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/builtin.hpp`, `machine.hpp`, `heap.hpp` and their tests
- `src/smd/cl/macroexpand/expand.hpp` and its test, for PUSHNEW
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver test
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/machine.hpp` and `macroexpand/expand.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

The macros that read and write a place: architecture custom ID `1306fc60-5d72-4d3d-872f-c60f22ec7018` in `docs/compiler_architecture.org`, section "Macros that read a place and then store into it".
Source anchor for that step's eventual post: the place access and the seven macros, `macroexpand/expand.hpp`, `a9c4f5f4-a7e3-4eb7-ab19-7cd81a1b16c3`.

SETF of the built-in places: section "SETF: storing forms that call functions"; anchors `7c8067c3-ba7d-452e-97b7-ce4b7eea7d8a` (`macroexpand/expand.hpp`), `3dd07104-488b-4cb6-ab1f-9819d0a081a7` (`eval/builtin.hpp`) and `72b9271c-0092-4d72-80d0-5ea54d76a317` (`eval/heap.hpp`).

DIV-0045 records that `+`, `-` and `*` overflow C++ `int` unchecked; it is a defect, and no test may pin it.

## Design obligations

A store into a vector replaces the car of a cell in the vector's own list, and a store into a string replaces one character in the string's own run of the heap's pool.
Say how FILL, REPLACE and the in-place sorts reach those stores: through the existing `%SET-` builtins one element at a time, through a new heap operation, or by building a new list or run and swapping it in.
A swap must keep the object's identity, since EQ of a string or a vector is identity of its handle.

REPLACE of a sequence into itself with overlapping regions must behave as if the source were copied first (CLHS REPLACE).
SORT of a list may reuse its conses; say whether it does, and what the original variable holds afterwards, and check SBCL only for what ANSI specifies.
SORT and STABLE-SORT call a Lisp predicate, so they iterate through the machine's walk frames, not C++ recursion, as the list sorts do.

PUSHNEW evaluates the item, then the place's arguments, then the keyword arguments, once each, left to right (CLHS 5.1.1.1); use the place access the last step built.

If a new builtin is needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 175 names and 1,475 characters.
Measure the largest corpus slice's peak memory against `cl-place-macros`, and keep every slice under about 4 GB.

Record each deliberate limit as a divergence that a test may pin, and append dated notes to DIV-0042, DIV-0043 and DIV-0044 for what this step closes.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
