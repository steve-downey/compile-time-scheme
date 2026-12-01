# Language lane: C4 — special-variables

Continue the stack from `cl-lexical-bindings` in a new worktree.
The C4 PR targets that branch while the earlier PRs remain unmerged.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

Implement `defvar`, `defparameter`, proclaimed special variables and local `(declare (special ...))` in supported body positions.
Bind special function parameters, `let` variables and `let*` variables dynamically, independent of their spelling.
`defvar` preserves an existing value and leaves an unbound variable unbound when no init form is supplied.
`defparameter` evaluates and installs its initializer on every evaluation.
Lexical capture and dynamic lookup must disagree in the prescribed case.
Restore dynamic bindings, including unboundness, after normal return, diagnosed error and nonlocal exit through `unwind-protect`.
A subsequent invocation must not observe an abandoned binding.

Before changing top-level processing, define how declarations and global proclamations become visible across the driver's read/elaborate/run phases.
Preserve declaration scope; recognizing a declaration without implementing its effect does not meet acceptance.
Source programs may be copied from the retired tag, but expectations come from the standard and SBCL.
Demonstrate red before implementation.
Run compile, test, lint, Debug and Asan matrix legs, interface-header verification and transclusion verification.
Record oracle version and actual comparisons.

## Exact file scope

- `src/smd/cl/symbol/symbol_table.hpp`, `symbol_table.test.cpp`
- `src/smd/cl/core/ast.hpp`, `ast.test.cpp`
- `src/smd/cl/elaborator/elaborate.hpp`, `elaborate.test.cpp`
- `src/smd/cl/eval/builtin.hpp`
- `src/smd/cl/eval/environment.hpp`, `environment.test.cpp`
- `src/smd/cl/eval/machine.hpp`, `machine.test.cpp`
- `src/smd/cl/conformance/driver.hpp`, `driver.test.cpp`
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`
- `src/smd/cl/conformance/sbcl_differential.test.cpp`
- `src/smd/cl/sender/machine_sender.test.cpp`
- `docs/compiler_architecture.org`
- the existing DIV-0014 record and `docs/divergences/README.md`
- `checklist.md`, `step-brief-language.md`

## Satisfied dependencies

Ordinary binding: architecture custom ID `d725bf3c-5e1a-499c-9014-5ca666bff940`.
Shared lexical locations and global values: architecture custom ID `e946e42c-c162-41c1-90b8-acf5bad9e971`.
Captured exits and result storage: architecture custom ID `2081f92c-f421-4102-a5fc-5b6c22995f13`.
C3 source anchors for its eventual post:

- Binding lowering: `elaborator/elaborate.hpp`, `f1012fb6-74ae-42be-b676-32575806d919`.
- Shared locations: `eval/environment.hpp`, `020a6c1e-eff0-4465-9be6-d212b975d4d7`.
- Assignment continuation: `eval/machine.hpp`, `ceb78089-417c-4b88-8dac-60950f2cae4d`.

## Design obligations

`let` calls carry their callable last to preserve the source leaf-order invariant; regular immediate lambda calls carry it first.
`let*` uses ordinary aux descriptors and permits repeated names.
`setq` waits for its value, mutates the nearest lexical pair or the global value slot, and never creates a lexical pair as a fallback.
Global variable lookup currently follows lexical lookup; introduce dynamic lookup with explicit declaration/proclamation semantics rather than a name convention.
The parameter binder resumes initializers through one frame and retains captured lexical block activations.
Restoring a special binding must preserve whether its previous value slot was unbound.
The trampoline can stop on step-budget exhaustion before continuation frames resume; include that exit in dynamic restoration rather than relying only on a normal frame pop.
The sender still diagnoses final closures because its completion cannot carry their storage.

DIV-0035 records an SBCL 2.2.9 compiler discrepancy for a required parameter captured by an optional initializer and later assigned.
The checked-in scalar oracle uses interpretation only for `closure.optional-capture`; other cases and manually checked error outcomes use compiled evaluation.
Do not broaden that exception: the interpreter accepts malformed duplicate `let` bindings.

Final reading before C++ edits: `docs/cpp-rules.md`.
