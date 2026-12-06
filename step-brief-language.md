# Language lane: nonlocal-control

Start from `cl-macro-integration` in a new worktree, branch `cl-nonlocal-control`.
The PR targets that branch while the language spine remains unmerged.
Code acceptance and posts remain separate; no step is complete until its post lands.
Dispatch waits for the spine's merge or an explicit decision to continue the stack.

## Goal and merge criterion

Add CATCH and THROW, and TAGBODY and GO, to the machine.
CATCH establishes a tag with dynamic extent; THROW searches the active catch frames for an EQ tag and unwinds to it, running UNWIND-PROTECT cleanups in order.
TAGBODY establishes lexical tags; GO transfers to a tag whose TAGBODY activation is still live, and is diagnosed after that activation has ended.
A THROW with no matching catch is diagnosed, as DIV-0011 records for the retired pivot; check the cleanup behaviour against SBCL rather than copying that record.

Demonstrate red before implementation; check semantic results against SBCL.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/core/ast.hpp` for the new core tags, each with the semantics existing tags cannot express
- `src/smd/cl/elaborator/elaborate.hpp`, `elaborate.test.cpp`
- `src/smd/cl/eval/machine.hpp` and its tests, for frames and the unwind record
- `src/smd/cl/macroexpand/expand.hpp` only for roles: a TAGBODY tag and a GO operand are not forms
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`, `sbcl_differential.test.cpp`, `driver.test.cpp`
- `src/smd/cl/sender/` tests where a completion changes
- `docs/compiler_architecture.org`, `docs/divergences/` for DIV-0011 and DIV-0021, `checklist.md`, this brief

This lane owns `eval/machine.hpp` and `core/ast.hpp` until it merges.
Make additional required file scope concrete before editing it.

## Satisfied dependencies

Blocks named by any symbol, and COND, CASE and RETURN: architecture custom ID `411fb344-259d-4e97-9d23-5a67f7d03b5b`.
Macro functions and top-level processing: `fc6fa06b-b9e3-49ab-80bc-d40a66f74981`.
C5d source anchors for its eventual post:

- COND and CASE expansion: `macroexpand/expand.hpp`, `d182ea25-6742-4e63-896d-ab213da3c874`.
- Block names as symbols: `elaborator/elaborate.hpp`, `13d9ea18-4fd9-40b8-a138-1f0d1f152fa2`.

## Design obligations

A block's activation number is bound in the lexical environment and carried by the unwind record; reuse that identity for TAGBODY rather than adding a second scheme.
Catch tags are values compared with EQ and searched dynamically, so CATCH frames belong on the continuation stack, not in the environment.
The unwind payload stays one value in this lane; the multiple-values lane widens it next and must not have to undo a second payload shape.
A GO tag is a symbol or an integer, and the forms of a TAGBODY are statements whose values are discarded.
Extend the expansion roles so user and host macros never expand a TAGBODY tag.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
