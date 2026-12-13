# Language lane: conditions-and-restarts, step two: restarts

Start from `main` in a new worktree, branch `cl-restarts`, after the signaling-and-handlers step merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

The first step of this lane signals conditions and runs handlers; this step adds restarts.

Add restart objects and RESTART-BIND, RESTART-CASE, WITH-SIMPLE-RESTART, FIND-RESTART, COMPUTE-RESTARTS, RESTART-NAME and INVOKE-RESTART.
Add the standard restart functions ABORT, CONTINUE, MUFFLE-WARNING, STORE-VALUE and USE-VALUE, and CERROR.
WARN establishes a MUFFLE-WARNING restart around its signal, so a handler can muffle a warning.
A restart's extent is dynamic, like a handler cluster's.
RESTART-BIND's restart runs its function where it is invoked, without unwinding; RESTART-CASE's transfers to the RESTART-CASE form, unwinding, and returns the values of its clause.
INVOKE-RESTART passes its arguments on and returns the values of a RESTART-BIND function.
An error that no handler takes still leaves the program on the error channel, with any restarts unused.

INVOKE-RESTART-INTERACTIVELY, restart reports, the debugger and DEFINE-CONDITION remain out of scope.
Record each as a note on DIV-0040 or as later work.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/eval/value.hpp`, `condition.hpp`, `heap.hpp`, `outcome.hpp`, `machine.hpp`, `builtin.hpp` and their tests
- `src/smd/cl/core/ast.hpp` and `src/smd/cl/elaborator/elaborate.hpp`, with tests, for operators no lowering expresses
- `src/smd/cl/macroexpand/expand.hpp` and its tests, for RESTART-CASE, WITH-SIMPLE-RESTART and any other host macro
- `src/smd/cl/conformance/` corpus, corpus test, differential, driver and driver test
- `src/smd/cl/sender/` where a completion changes
- `docs/compiler_architecture.org`, `docs/divergences/` for DIV-0040, `checklist.md`, `docs/cl-language-plan.md`, this brief

This lane owns `eval/value.hpp`, `eval/machine.hpp` and `core/ast.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Signaling and handlers: architecture custom ID `0ae7207b-08ef-4d69-900a-795d4eab0839`.
Source anchors for that step's eventual post:

- The condition value: `eval/value.hpp`, `cb0a8219-a6e9-457b-97fd-dd760ca4c481`.
- The standard types and slots: `eval/condition.hpp`, `ec82520e-1eee-4ee4-90d2-10aafb11e37b`.
- Making a condition from SIGNAL's, ERROR's or WARN's arguments: `eval/condition.hpp`, `0407b927-76f0-4afd-8b72-7b25b5118f44`.
- The handler and signal frames: `eval/machine.hpp`, `c0b1f326-cf8c-4f5a-a5fe-ce852045996b`.
- Signaling, the handler search and the machine's own errors: `eval/machine.hpp`, `0d661282-8d5b-413d-83c1-97334c0f29fa`.
- One arity table for the machine and direct calls: `eval/builtin.hpp`, `17133e21-d839-407d-ae6e-5d4c824ff450`.
- Which argument a builtin rejected by type: `eval/builtin.hpp`, `9e322aed-e59f-4c25-9c43-3412585a32df`.
- HANDLER-BIND, HANDLER-CASE and IGNORE-ERRORS: `macroexpand/expand.hpp`, `cd7b70a2-57dd-4fcf-904f-16484da00b12`.

## Design obligations

Say how a restart is represented as a value, and keep capacity out of the value's type (decision D14).
Say whether restart clusters are frames on a chain with their own register, as handler clusters are, and how COMPUTE-RESTARTS walks them in order, innermost first.
RESTART-CASE transfers before its clause runs; say whether it reuses HANDLER-CASE's BLOCK and TAGBODY expansion, and how the clause receives INVOKE-RESTART's arguments, which may be several.
Say whether a restart is associated with a condition (CLHS 9.1.4.2.4) and, if not, record that a restart is visible to every condition.
Say which errors the machine signals now establish restarts, if any, such as USE-VALUE for an unbound variable; SBCL establishes several, and the corpus must not depend on ones `cl` does not.
State what the corpus can observe; restart names and which restart ran are portable answers, report text is not.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
