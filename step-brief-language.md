# Language lane: C2a — optional-and-rest

This is preparation for the next assignment, not authorization to implement it.
C1 code is proposed on `cl-function-values`, stacked on `cl-language-plan`.
C1's checklist box stays open until its implementation and post land.
When C2a is assigned, branch from the accepted C1 revision in a new worktree;
its PR targets the C1 branch while the earlier stack remains unmerged.

## Goal and merge criterion

Add ordinary optional parameters, initialization forms, supplied-p bindings,
and a trailing rest parameter to the common named/anonymous function binder.
Absent optional arguments evaluate defaults in the environment containing
previous parameter bindings; supplied NIL must remain distinguishable from
an omitted argument.
Binding resumes through machine continuations, never C++ evaluation recursion.
Keywords and aux parameters belong to C2b; macro lambda lists belong to C5c.

The corpus leads: obtain source programs from the retired tag, then take
expectations from the specification and SBCL, demonstrate red, implement.
Compile, test, lint, both test-matrix legs, interface-header verification,
and transclusion verification are the merge criterion.
Record which SBCL comparisons actually ran and the oracle version.

## Exact file scope

- `src/smd/cl/core/ast.hpp`, `ast.test.cpp`
- `src/smd/cl/elaborator/elaborate.hpp`, `elaborate.test.cpp`
- `src/smd/cl/eval/heap.hpp`, `heap.test.cpp`
- `src/smd/cl/eval/machine.hpp`, `machine.test.cpp`
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`
- `src/smd/cl/conformance/driver.test.cpp`
- `src/smd/cl/conformance/sbcl_differential.test.cpp`
- `src/smd/cl/sender/machine_sender.test.cpp`
- `docs/compiler_architecture.org`
- the existing DIV-0024 record and `docs/divergences/README.md`
- `checklist.md`, `step-brief-language.md`

## Satisfied dependencies

Architecture: `docs/compiler_architecture.org` custom ID
`2081f92c-f421-4102-a5fc-5b6c22995f13`.
Callable values: `eval/value.hpp`, UUID
`6c76aa23-f1b9-411e-a355-5fdc398d4f38`.
Shared lambda emission: `elaborator/elaborate.hpp`, UUID
`50138b42-e420-48f2-8619-2900be92715c`.
Indirect invocation: `eval/machine.hpp`, UUID
`95fa9c36-2d2e-42ea-8f72-41c1ff12dde0`.
These C1 anchors are the regions its post can transclude after merge.

## Design obligations

Parameter initialization expressions must live in owned core storage and
participate in the elaborator's role pass; parameter names are syntax.
Use one binder for DEFUN, lambda calls, FUNCALL and APPLY.
Review ordinary lambda-list constraints and omitted/supplied NIL against SBCL.
The previous iteration's required-only restriction is not an oracle answer.

Capture keeps shared binding pairs and separate lexical block activations.
Do not discard either environment while binding a default or a rest list.
The heap's list view discards an improper tail; APPLY's explicit final-tail
check is required independently of rest binding.
Returned conformance reports own their core, symbol table and heap.
The sender diagnoses a final closure result; callable intermediates work.

Final reading before C++ edits: `docs/cpp-rules.md`.
