# Language lane: C2b — keyword-and-aux

Continue the language stack from `cl-optional-rest` in a new worktree.
The C2b PR targets that branch while the earlier PRs remain unmerged.
Code acceptance and posts are tracked separately in `checklist.md`; no step is fully complete until its post lands.

## Goal and merge criterion

Complete ordinary lambda lists with `&key`, explicit keyword names, supplied-p, `&allow-other-keys`, and sequential `&aux` initialization.
Use the same binder for named functions, lambdas, `funcall` and `apply`.
Cover rest combined with key, duplicate call-site keys (leftmost wins), unknown keys, odd tails, and call-site `:allow-other-keys`.
Check observable argument/default evaluation order with SBCL.
Review ANSI minimums for lambda parameters and call arguments; the existing limit of 16 cannot support a claim of full ordinary lambda-list conformance.
Close DIV-0024 for ordinary lambda lists; macro destructuring and `&whole`/`&environment` remain with C5c.

Obtain source programs from the retired tag where available, derive expectations from the specification and SBCL, demonstrate red, then implement.
The retired closure and elaborator test files had no reusable optional/rest programs for C2a, so that corpus is specification-derived.
Run compile, test, lint, Debug and Asan test-matrix legs, interface-header verification and transclusion verification.
Record which SBCL comparisons ran and the oracle version.

## Exact file scope

- `src/smd/cl/core/ast.hpp`, `ast.test.cpp`
- `src/smd/cl/elaborator/elaborate.hpp`, `elaborate.test.cpp`
- `src/smd/cl/eval/machine.hpp`, `machine.test.cpp`
- `src/smd/cl/conformance/driver.hpp`, `driver.test.cpp`
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`
- `src/smd/cl/conformance/sbcl_differential.test.cpp`
- `src/smd/cl/sender/machine_sender.test.cpp`
- `docs/compiler_architecture.org`
- `docs/divergences/DIV-0024-lambda-list-keywords-diagnosed.md`
- `docs/divergences/README.md`
- `checklist.md`, `step-brief-language.md`

## Satisfied dependencies

Callable values and captured exits: architecture custom ID `2081f92c-f421-4102-a5fc-5b6c22995f13`.
Optional/rest binding: architecture custom ID `4e1d229a-bb53-4682-94ce-9d90cea14431`.
C2a source anchors for its eventual post:

- Parameter metadata: `core/ast.hpp`, `4e0247ba-930a-4f0c-9be3-4a3b67cb99b5`.
- Lambda-list parser: `elaborator/elaborate.hpp`, `35ba1c34-2b0a-45ef-b849-d19b54b13052`.
- Resumable binder: `eval/machine.hpp`, `485a81ed-5f4c-43a1-9d7a-b29e8ec4a95b`.

## Design obligations

Explicit init forms are lambda children; descriptors contain child ordinals, and the last child is the body.
The role pass marks parameter syntax separately and exposes only initializer positions to expression elaboration.
The emission algebra appends sparse initializer results keyed by the specification's source index; lambda parsing consumes them without orphan core wrappers.
The binder's optional frame carries the argument values and partially extended callee scope, retaining lexical block identities.
Extend that state for key/aux rather than adding evaluation recursion or separate invocation paths.
Keep resource limits diagnosed, including initializer child capacity and rest-list allocation.
The sender still diagnoses final closure results because its completion does not carry their storage.

Final reading before C++ edits: `docs/cpp-rules.md`.
