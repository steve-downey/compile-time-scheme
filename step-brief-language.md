# Control: MACROLET, SYMBOL-MACROLET and shadowing

Start in a new worktree, branch `cl-local-macros`, from `main` once `cl-iteration` merges, or on top of it if it has not.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

The iteration step added FLET and LABELS as a lowering after every macro is expanded, and left three gaps in DIV-0052:

- MACROLET is not implemented (item 2);
- SYMBOL-MACROLET is not implemented (item 2);
- a local function does not shadow a user macro of the same name, because user macros expand first (item 3, a `defect`).

This step adds MACROLET and SYMBOL-MACROLET, and makes FLET and LABELS shadow a global macro, and MACROLET shadow a global or local function, within their scope, as CLHS 3.1.2.1.2 says.
Close each item with a dated note on DIV-0052.

Demonstrate red before implementation; check semantic results against SBCL.
Corpus cases must use only forms `cl` has; run each case through the driver at run time before trusting SBCL's agreement.
Avoid the names of standard functions for local functions and macros: SBCL's package locks reject them (DIV-0052 item 4).
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/macroexpand/expand.hpp` and its test
- `src/smd/cl/conformance/driver.hpp` and its tests, if a local macro's expansion function must be evaluated through the driver's macro callback; say how first
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

Make additional required file scope concrete before editing it.

## Satisfied dependencies

Iteration and local functions: architecture custom ID `d65b8dbb-0d5d-4337-920e-5df329cc0342` in `docs/compiler_architecture.org`, section "Iteration and local functions".
Source anchors for that step's eventual post: the loops, `macroexpand/expand.hpp`, `e266b68f-7c4b-4e19-b0db-0c0c55165237`; FLET and LABELS lowered onto LET and FUNCALL, `macroexpand/expand.hpp`, `dcaebf5e-7e99-45f2-a233-f96fed3d666b`.
`detail::local_functions` finds which binder a name means with an inherited scope from `scan_down`; `detail::next_macro_call` finds the leftmost outermost user macro call, and is where a call shadowed by a local function must stop counting as a macro call.

## Design obligations

A user macro is a global macro slot that DEFMACRO fills at top level, and the driver evaluates its expansion function when the expander offers it a call.
A MACROLET definition is a local expansion function that exists only while its body is expanded; say how it is made into something the expander can call, where it lives, and when it is discarded.
Say what environment a MACROLET expansion function sees: CLHS says it may refer to enclosing MACROLET and SYMBOL-MACROLET definitions but not to local variables or functions.

Say how SYMBOL-MACROLET's symbol is replaced in evaluated positions only, and what SETQ and SETF of a symbol macro become.

Say how the scope of a local function, a local macro and a global macro of the same name is decided at each call, and test each pairing both ways.

Every answer an earlier step gave without an error must stay the same.
If new names are interned, say whether the symbol tables grow; the builtins are 273 names and 2,233 characters, the unit tests' tables 384 entries and 3,072 characters.
Measure the largest corpus slice's peak memory in Debug against `cl-iteration`.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
