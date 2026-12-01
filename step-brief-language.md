# Language lane: C3 — lexical-bindings

Continue the stack from `cl-keyword-aux` in a new worktree.
The C3 PR targets that branch while the earlier PRs remain unmerged.
Code acceptance and posts are tracked separately; a step is complete only after its post lands.

## Goal and merge criterion

Implement parallel `let`, sequential `let*`, and ordered `setq` pairs, including empty forms and omitted initializers.
Lower binding forms through existing function machinery where their scope and evaluation rules agree.
Add a primitive core operation only for assignment, which existing forms cannot express.
`let` init forms see the outer scope; `let*` init forms see preceding bindings.
Assignment updates the nearest shared lexical location and returns the last assigned value.
Two escaping closures over one parameter must observe each other's writes; closures from separate calls must remain independent.
For an unbound lexical name, `setq` updates or establishes the symbol's global value slot, never a fresh lexical binding.

Obtain source programs from the retired tag where available; derive expectations from the standard and SBCL, demonstrate red, then implement.
Run compile, test, lint, Debug and Asan matrix legs, interface-header verification and transclusion verification.
Record the oracle version and which comparisons ran.

## Exact file scope

- `src/smd/cl/core/ast.hpp`, `ast.test.cpp`
- `src/smd/cl/elaborator/elaborate.hpp`, `elaborate.test.cpp`
- `src/smd/cl/eval/environment.hpp`, `environment.test.cpp`
- `src/smd/cl/eval/heap.hpp`, `heap.test.cpp`
- `src/smd/cl/eval/machine.hpp`, `machine.test.cpp`
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`
- `src/smd/cl/conformance/driver.test.cpp`
- `src/smd/cl/conformance/sbcl_differential.test.cpp`
- `src/smd/cl/sender/machine_sender.test.cpp`
- `docs/compiler_architecture.org`
- `docs/divergences/README.md` and the existing lexical-binding divergence records
- `checklist.md`, `step-brief-language.md`

## Satisfied dependencies

Callable values and captured exits: architecture custom ID `2081f92c-f421-4102-a5fc-5b6c22995f13`.
Ordinary binding: architecture custom IDs `4e1d229a-bb53-4682-94ce-9d90cea14431` and `d725bf3c-5e1a-499c-9014-5ca666bff940`.
C2b source anchors for its eventual post:

- Metadata: `core/ast.hpp`, `626808de-25c7-42e6-a568-55875b5f7aa5`.
- Parser: `elaborator/elaborate.hpp`, `884459e1-a7f4-4807-812d-282564d677a2`.
- Binder: `eval/machine.hpp`, `1823f249-cc21-4e8d-b9f3-6da0c78da9e2`.

## Design obligations

Lexical environments already share heap binding pairs; update the nearest pair rather than copying its value into a new binding.
The heap currently exposes const cell access, so add a deliberate mutation operation for locations.
Parallel bindings can use required parameters and evaluated arguments; sequential bindings can use aux initialization or nested lambdas, provided shadowing and evaluation order remain correct.
Parameter names are syntax; initializers remain owned core children.
The last lambda child is the body, after all explicit init forms.
The binder's 64-parameter capacity counts specifications, with separate storage for supplied-p names.
The convenience conformance driver has smaller reader/core defaults; large-form tests must configure storage explicitly.
The sender still diagnoses final closure results because its completion does not carry their storage.

SBCL 2.2.9.debian's compiler returns `1` for `(funcall ((lambda (x &optional (f (lambda () x))) (setq x 9) f) 1))`; its interpreter (`sb-ext:*evaluator-mode* :interpret`) returns `9`, matching shared lexical binding semantics.
Use the interpreter for that corpus witness and record the oracle discrepancy; retain compiled checks for other cases, since the interpreter accepts duplicate `let` bindings that the compiler diagnoses.

Final reading before C++ edits: `docs/cpp-rules.md`.
