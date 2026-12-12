# Language lane: conditions-and-restarts

Start from `main` in a new worktree, branch `cl-conditions`, after multiple-values merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

This lane has two steps; this brief is for the first.
The first step signals conditions and handles them.
The second, restarts, gets its own brief from the representation the first leaves.

Add condition objects for a fixed set of standard types and their supertypes: `condition`, `serious-condition`, `error`, `simple-error`, `warning`, `simple-warning`, `type-error`, `control-error`, `program-error`, `unbound-variable` and `undefined-function`.
Add SIGNAL, ERROR, WARN, HANDLER-BIND, HANDLER-CASE and IGNORE-ERRORS, with TYPEP for condition types and enough reader functions to tell conditions apart.
A handler runs without unwinding, at the point of signaling, with the handlers that were active when it was established.
It declines by returning, and it transfers by an ordinary nonlocal exit.
A program error the machine diagnoses today, such as an unbound variable, an undefined function, a wrong argument count or a throw with no matching catch, is signaled as the matching condition type, so a handler can see it before any cleanup runs.
An error that no handler takes still leaves the program on the error channel.

DEFINE-CONDITION, condition slots beyond the standard readers, restarts and the debugger are out of scope.
Record each as a divergence or as the second step's work.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `heap.hpp`, `outcome.hpp`, `machine.hpp`, `builtin.hpp` and their tests
- `src/smd/cl/core/ast.hpp` and `src/smd/cl/elaborator/elaborate.hpp`, with tests, for operators no lowering expresses
- `src/smd/cl/macroexpand/expand.hpp` and its tests, for HANDLER-CASE, IGNORE-ERRORS and any other host macro
- `src/smd/cl/conformance/` corpus, corpus test, differential, driver and driver test
- `src/smd/cl/sender/` where a completion changes
- `docs/compiler_architecture.org`, `docs/divergences/` for DIV-0011, `checklist.md`, this brief

This lane owns `eval/value.hpp`, `eval/machine.hpp` and `core/ast.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Multiple values: architecture custom ID `03ecba98-5ed6-4919-b7ce-20ba887df9ca`.
Multiple-values source anchors for its eventual post:

- The values carrier: `eval/outcome.hpp`, `4d13956c-6d19-41bf-b7b2-041b1a4d9b19`.
- Which subforms contribute all their values: `eval/machine.hpp`, `d790cbf4-a399-4c5f-97fd-11f8ca7d7cdf`.
- VALUES-LIST: `eval/builtin.hpp`, `93f44012-3178-4d0c-8269-b3717d4c1677`.
- The multiple-value host macros: `macroexpand/expand.hpp`, `31e62aa7-4da7-4c7b-9a99-1654be63728f`.

## Design obligations

Say how a condition is represented as a value, and keep capacity out of the value's type (decision D14).
Handler extent is dynamic: say whether the handler clusters are frames, as catches are, or another stack, and how a handler running at signal time sees only the clusters outside its own.
Signaling must not unwind, so the machine's diagnosed errors become signals raised where they occur; say which errors become which types, and which stay plain machine errors, such as a spent step budget or a full heap.
HANDLER-CASE transfers before its clause runs, and its clause receives the condition; IGNORE-ERRORS returns `nil` and the condition as two values.
DIV-0011 is closed for `cl` when an uncaught throw signals `control-error` before unwinding, as SBCL does.
State what the corpus can observe; condition messages are not portable answers, so observe types through TYPEP or through which handler ran.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
