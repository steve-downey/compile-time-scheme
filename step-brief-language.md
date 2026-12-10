# Language lane: multiple-values

Start from `main` in a new worktree, branch `cl-multiple-values`, after nonlocal-control merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

Let a form return any number of values, including none.
Add VALUES, MULTIPLE-VALUE-BIND, MULTIPLE-VALUE-CALL, MULTIPLE-VALUE-LIST and MULTIPLE-VALUE-PROG1.
A context that wants one value takes the first, or NIL when there are none.
The values of a body's last form, and those carried by RETURN-FROM and THROW, reach the receiving form intact, including across UNWIND-PROTECT cleanups.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/outcome.hpp`, `machine.hpp`, `builtin.hpp` and their tests
- `src/smd/cl/core/ast.hpp` and `src/smd/cl/elaborator/elaborate.hpp`, with tests, for operators no lowering expresses
- `src/smd/cl/macroexpand/expand.hpp` and its tests, for any operator that is a host macro and for binding roles
- `src/smd/cl/conformance/` corpus, corpus test, differential and driver test
- `src/smd/cl/sender/` where a completion changes
- `docs/compiler_architecture.org`, `docs/divergences/` for DIV-0019 and DIV-0020, `checklist.md`, this brief

This lane owns `eval/machine.hpp` and `core/ast.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Catches, throws and tagbodies: architecture custom ID `dd565386-f761-44cf-b10e-a69011e9f874`.
Nonlocal-control source anchors for its eventual post:

- Catch and tagbody frames: `eval/machine.hpp`, `4ff98c9e-119d-429d-8299-74892ae959df`.
- TAGBODY and GO emission: `elaborator/elaborate.hpp`, `0a703dfc-5362-49b6-b5ea-9e2a92f3d183`.
- Statements that expand to atoms: `macroexpand/expand.hpp`, `fd714faf-0d6c-43e8-9936-d15b035255fc`.

## Design obligations

Choose one carrier for a completed evaluation's values and use it for the value channel and the unwind payload alike.
Capacity must not become part of a value's type (decision D14); ANSI requires at least 20 values.
List every frame that receives a value and say whether it takes one value or passes all of them.
GO carries a statement ordinal as its payload and discards nothing; its frame must not confuse that with a values bundle.
`k_protect` saves and re-emits a whole outcome, so it should preserve a bundle without a special case; test that it does.
State what the corpus can observe, and extend the expectation vocabulary if scalars are not enough.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
