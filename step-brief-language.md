# Language lane: C5d — macro-integration

Continue the stack from `cl-macro-functions` in a new worktree.
The C5d PR targets that branch while its predecessors remain unmerged.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

Complete host COND and CASE as expansions, including single evaluation of the
CASE key form, implicit PROGN in clauses, the empty-clause and T/OTHERWISE
rules, and the value of a test-only COND clause.
Repair `(block nil ...)` in the affected elaborator role handling, closing
DIV-0023 with a language-level witness.
Rerun the full spine corpus through the integrated pipeline and show that
macroexpansion has not changed non-macro programs.

Record which parts of the retired pivot's language surface now have
independently checked witnesses and which belong to later lanes.
Review the later lanes' prerequisites against the resulting representation,
then write their separate briefs and file-ownership rules before dispatch.
Nonlocal control and multiple values remain below the spine.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/macroexpand/expand.hpp`, `expand.test.cpp`
- `src/smd/cl/elaborator/elaborate.hpp`, `elaborate.test.cpp` for BLOCK NIL
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`, `sbcl_differential.test.cpp`, `driver.test.cpp`
- `docs/compiler_architecture.org`
- `docs/divergences/DIV-0023-block-nil-rejected.md`, `README.md`, and any record a witness closes
- `docs/cl-language-plan.md` §4 for the reviewed lane prerequisites
- `checklist.md`, `step-brief-language.md`

Make additional required file scope concrete before editing it.

## Satisfied dependencies

Macro functions and top-level processing: architecture custom ID `fc6fa06b-b9e3-49ab-80bc-d40a66f74981`.
Backquote, dotted data and GENSYM: `e254e5b4-f864-4af1-ade7-04afc605b464`.
Host expansion and storage invariants: `114eb762-0f63-4a15-a328-c8c029a3a02f`.
C5c source anchors for its eventual post:

- Macro lambda-list translation: `macroexpand/macro_lambda.hpp`, `5ee36dc2-e041-4da8-bb44-1338e929e2d0`.
- Datum to heap reflection: `macroexpand/datum_value.hpp`, `8401733f-c558-4fbc-8998-e5ffe0cf4f9f`.
- Heap to datum reification: `macroexpand/datum_value.hpp`, `a65ae425-b6ed-487c-881f-28c295cbee74`.
- Splice and call search: `macroexpand/expand.hpp`, `6a27d4f1-b760-48ad-baf7-a0c5afdec6f4`.
- Expansion loop: `macroexpand/expand.hpp`, `68d06a55-5bb9-40ad-b5ee-f284dc150c2f`.
- Top-level processing: `conformance/driver.hpp`, `d4799082-584a-4508-8297-ac0d43a432af`.

## Design obligations

Host macros expand after user macros, bottom-up, in `detail::expand_hosts`.
COND and CASE join WHEN, UNLESS, AND and OR there; keep evaluation counts and
short-circuiting, and use fresh uninterned temporaries for a CASE key.
User macros may expand into COND or CASE, and a user macro must still see a
host conditional in its arguments as written.

The macro slot holds a `closure_ref`; DEFMACRO and DEFUN replace each other.
Every expansion permanently spends heap cells and closures, as LET already
does; size corpus cases to the default limits or configure them explicitly.
DEFMACRO is top-level only, expansions must have source syntax, and keyword
destructuring is diagnosed, all under DIV-0037.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
