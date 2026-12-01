# Language lane: C5c — macro-functions

Continue the stack from `cl-backquote-gensym` in a new worktree.
The C5c PR targets that branch while its predecessors remain unmerged.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

Implement DEFMACRO with persistent program-wide macro definitions.
Use a distinct macro lambda-list front end supporting destructuring, &body,
&whole and &environment in their specified contexts, and ordinary initialized
parameters where their rules agree.
Represent the expansion environment explicitly and document its supported use.
Run macro bodies through the authoritative evaluator and copy their results into
owned datum storage with diagnosed capacities.

Process top-level forms and top-level PROGN children in source order so later
forms can use earlier macro definitions and helper functions.
Document how this source evaluator differs from COMPILE-FILE/EVAL-WHEN.
A macro may return another macro call; repeat expansion with bounded fuel.
Quoted calls remain data.

Demonstrate red before implementation; check semantic results against SBCL.
Witness persistent definitions, macro-to-macro expansion, expansion loops,
malformed output, exhausted datum storage, and errors in macro bodies.
Address the live-tree portions of DIV-0010 and DIV-0024 that this implements.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/macroexpand/expand.hpp`, `expand.test.cpp`
- New macro lambda-list and datum/value bridge components under `src/smd/cl/macroexpand/`, with their tests and local CMake entries
- `src/smd/cl/symbol/symbol_table.hpp`, `symbol_table.test.cpp` if macro-slot operations need changes
- `src/smd/cl/eval/builtin.hpp`, `builtin.test.cpp`, `machine.hpp`, `machine.test.cpp`, `value.hpp` if expansion-environment values need representation
- `src/smd/cl/conformance/driver.hpp`, `driver.test.cpp`
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`, `sbcl_differential.test.cpp`
- `src/smd/cl/conformance/CMakeLists.txt` if the public bridge needs dependency propagation
- `docs/compiler_architecture.org`
- `docs/divergences/DIV-0010-defmacro-scope-and-lambda-list.md`, `DIV-0024-lambda-list-keywords-diagnosed.md`, `README.md`
- `checklist.md`, `step-brief-language.md`

Make additional required file scope concrete before editing it.
COND, CASE and BLOCK NIL belong to C5d.

## Satisfied dependencies

Declaration/source-order processing: architecture custom ID `213fb8c8-78cb-48bb-aef2-68f3170ec4e9`.
Host expansion and storage invariants: `114eb762-0f63-4a15-a328-c8c029a3a02f`.
Backquote, dotted data and GENSYM: `e254e5b4-f864-4af1-ade7-04afc605b464`.
C5b source anchors for its eventual post:

- Backquote normalization: `macroexpand/expand.hpp`, `e3bf205e-849b-4d62-9206-91df14e5a9ec`.
- Dotted reader syntax: `reader/detail/forms.hpp`, `8aabe5dd-401e-4c52-ae9e-07f21a7c763c`.
- GENSYM protocol: `eval/builtin.hpp`, `c70bfa18-d14e-44d8-bd95-a7e5bed07fa1`.

## Design obligations

The current expansion API is stateless except for its shared symbol table.
The evaluator table's macro slot is still std::monostate; replace that with an
honest binding representation without borrowing from per-form source storage.
The driver retains one core arena and heap across top-level evaluations.
Earlier function closures and special-variable proclamations therefore persist.
The elaboration-only driver path evaluates no definitions or proclamations.

Backquote normalization runs before host expansion, even within quoted source;
ordinary quoted macro-looking lists remain opaque.
Normalize macro arguments consistently with that reader-style representation.
GENSYM reads the dynamic *GENSYM-COUNTER* slot; explicit integer arguments do
not read or increment it. Names are copied into symbol storage.
Vector templates remain diagnosed under DIV-0036.
Dotted data is a nonempty prefix plus final cdr, and may occur in macro results;
a dotted expression may still be malformed executable source.

Preserve I1/I2 when synthesizing or reifying source.
No returned macro expansion may borrow a cons cell or string from scratch storage.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
