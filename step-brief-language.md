# Language lane: C5a — expansion-pass

Continue the stack from `cl-special-variables` in a new worktree.
The C5a PR targets that branch while its predecessors remain unmerged.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

Add a datum-to-datum expansion stage with `when`, `unless`, `and` and `or` as its first consumers.
Preserve selected values, short circuiting and evaluation count.
Keep quoted data opaque and distinguish executable forms from names, binding syntax and declarations with inherited roles or an equivalent scheme.
Traverse executable lambda bodies and initialization forms in their proper scopes.
Use uninterned symbol identity for the temporary that prevents `or` from evaluating a successful test twice.
The Lisp-visible `gensym` function belongs to C5b.

Demonstrate red before implementation.
Test nested expansions, quote opacity, name collisions, unchanged programs, output capacity and rewrite-limit diagnoses.
Run compile, test, lint, Debug and Asan matrix legs, interface-header verification and transclusion verification.
Record the SBCL version and actual comparisons; scalar comparisons do not compare conditions or heap identity.

## Exact file scope

- `src/smd/cl/macroexpand/expand.hpp`, `expand.test.cpp`, `CMakeLists.txt` (new)
- `src/smd/cl/CMakeLists.txt`
- `src/smd/cl/conformance/CMakeLists.txt`
- `src/smd/cl/conformance/driver.hpp`, `driver.test.cpp`
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`
- `src/smd/cl/conformance/sbcl_differential.test.cpp`
- `docs/compiler_architecture.org`
- `checklist.md`, `step-brief-language.md`

If a separate component becomes necessary, make its scope concrete before editing it.
No later macro-function or backquote implementation belongs in this step.

## Satisfied dependencies

Ordinary lambda binding: architecture custom ID `d725bf3c-5e1a-499c-9014-5ca666bff940`.
Shared lexical locations: architecture custom ID `e946e42c-c162-41c1-90b8-acf5bad9e971`.
Declaration and proclamation scope: architecture custom ID `213fb8c8-78cb-48bb-aef2-68f3170ec4e9`.
C4 source anchors for its eventual post:

- Body declarations: `elaborator/elaborate.hpp`, `e7f82659-b888-41bb-a9ac-2ad3d775ca8a`.
- Inherited reference classification: `elaborator/elaborate.hpp`, `722bb8d3-66bf-4d01-938e-1c59b5677719`.
- Dynamic restoration and budget exit: `eval/machine.hpp`, `ebf5ab4f-2564-4243-8b06-4fdeba63e416`.

## Design obligations

The convenience driver now reads, elaborates and runs each top-level form in order, retaining one arena, symbol table and machine heap.
Top-level `progn` exposes its forms in source order, including nested top-level `progn`.
Each evaluated top-level form receives a fresh evaluation step budget.
A `defvar` or `defparameter` proclamation affects subsequent top-level elaboration; earlier lambda binding classifications remain fixed.
The elaboration-only `read_and_elaborate_all` API executes no proclamations.
Integrate expansion before elaboration without changing these visibility rules; C5c will use the same ordering for macro definitions.

The oracle wrapper evaluates the source program before printing it, since a bare source `progn` inside `prin1` loses top-level proclamation visibility.
DIV-0035 retains the one interpreter exception for `closure.optional-capture`; do not broaden it.
The sender still diagnoses final closures because its completion cannot carry their storage.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
