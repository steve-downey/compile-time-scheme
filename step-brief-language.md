# Control: iteration and local functions

Start in a new worktree, branch `cl-iteration`, from `main` once `cl-string-streams` merges, or on top of it if it has not.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl` has BLOCK, RETURN-FROM, RETURN, TAGBODY, GO and recursive DEFUN, but none of the forms a program iterates with or names a local function with.
DOTIMES, DOLIST, DO, simple LOOP, FLET and LABELS are each "the head of a form must name a function" or "undefined function", and no divergence record says so.
The string-streams step found this when four of its corpus cases needed DOTIMES, DOLIST or FLET and had to be rewritten with MAPC and DEFUN.

This step adds:

- DOTIMES and DOLIST, with the optional result form, and RETURN out of their implicit NIL block;
- DO and DO*, with step forms, end test and result forms, and the implicit TAGBODY of the body;
- simple LOOP, a body of compound forms repeated until RETURN; the extended LOOP is out of scope;
- FLET and LABELS, with LABELS functions able to call themselves and each other, and `#'name` naming a local function;
- MACROLET, only if FLET and LABELS make it nearly free; otherwise say so and leave it.

Record the gap first, as a divergence record or a dated note on the nearest one, then close it with a dated note.

Demonstrate red before implementation; check semantic results against SBCL.
Corpus cases must use only forms `cl` has; run each case through the driver at run time before trusting SBCL's agreement.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/macroexpand/expand.hpp` and its test, for the forms that are macros over BLOCK, TAGBODY, LET and SETQ
- `src/smd/cl/elaborator/` and its test, for FLET and LABELS if they need a local function namespace the elaborator does not have; say why first
- `src/smd/cl/core/` and `src/smd/cl/eval/machine.hpp` and their tests, only if a local function binding needs a new core node or machine frame; say what it is first
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver tests
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

Make additional required file scope concrete before editing it.

## Satisfied dependencies

String output streams: architecture custom ID `487f13b9-3136-4110-869a-c3637a73771d` in `docs/compiler_architecture.org`, section "String output streams".
Source anchors for that step's eventual post: the stream value, `eval/value.hpp`, `27de64b8-61b4-4213-97f6-af7621780b0d`; the stream functions, `eval/machine.hpp`, `7d078747-958c-422e-a47e-232f024685b5`; WITH-OUTPUT-TO-STRING, `macroexpand/expand.hpp`, `c209d45d-c0db-4323-a33c-7841ea728d4f`.
WITH-OUTPUT-TO-STRING and the place macros (INCF, PUSH and the rest) are host macros in `macroexpand/expand.hpp`; DOTIMES, DOLIST and DO can follow the same pattern.
BLOCK and TAGBODY are special operators the elaborator already recognizes.

## Design obligations

Say which forms are host macros and which need the elaborator, and why.
A host macro must not capture a user's variable: say how DOTIMES and DO name the temporaries they introduce, or why they introduce none.

DOTIMES evaluates its count once; DOLIST evaluates its list once; DO steps in parallel and DO* in sequence.
CLHS leaves open whether DOTIMES and DOLIST bind their variable once or afresh each time; say which `cl` does, and test a closure over the variable only if the answer is pinned.

FLET's functions see the enclosing function bindings, and LABELS's see each other; say how a local function shadows a global one and a builtin, and how FUNCTION and `#'` find it.
DIV-0009 recorded recursive DEFUN as unsupported and names FLET and LABELS; say whether LABELS needs anything DEFUN's self-reference did not.

Every answer an earlier step gave without an error must stay the same.
If new names are interned, say whether the symbol tables grow; the builtins are 273 names and 2,233 characters, the unit tests' tables 384 entries and 3,072 characters.
Measure the largest corpus slice's peak memory in Debug against `cl-string-streams`.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
