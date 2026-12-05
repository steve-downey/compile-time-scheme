# Language lane: C5b — backquote-and-gensym

Continue the stack from `cl-expansion-pass` in a new worktree.
The C5b PR targets that branch while its predecessors remain unmerged.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

Implement list backquote templates, nested depth, unquote and unquote-splicing as datum expansion.
Spliced expressions run once; nested commas reach the correct depth.
Implement Lisp-visible `gensym` with uninterned identities and document its supported argument surface and diagnostics against CLHS.
Keep executable vector templates diagnosed and record that staging limit as a scope decision.

The reader currently lacks dotted lists.
Add dotted syntax and its datum/printer representation, with reader differential coverage, when testing dotted backquote templates.
Do not claim full backquote while silently omitting dotted templates.
Address DIV-0006 and DIV-0008 on the live surface, and update DIV-0022 when dotted syntax lands.

Demonstrate red before implementation.
Check semantic results with SBCL; exact backquote expansions and uninterned print names are implementation-dependent.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- `src/smd/cl/macroexpand/expand.hpp`, `expand.test.cpp`
- `src/smd/cl/reader/datum.hpp`, `datum.test.cpp`, `read.test.cpp`
- `src/smd/cl/reader/detail/forms.hpp`, `read_context.hpp`, `token_datum.hpp`
- `src/smd/cl/printer/prin1.hpp`, `prin1.test.cpp`
- `src/smd/cl/elaborator/elaborate.hpp`, `elaborate.test.cpp`
- `src/smd/cl/eval/builtin.hpp`, `builtin.test.cpp`, `machine.hpp`, `machine.test.cpp`
- `src/smd/cl/symbol/symbol_table.hpp`, `symbol_table.test.cpp` if shared checked fresh-symbol construction is needed
- `src/smd/cl/conformance/driver.hpp`, `driver.test.cpp`
- `src/smd/cl/conformance/corpus.hpp`, `corpus.test.cpp`, `sbcl_differential.test.cpp`, `reader_differential.test.cpp`
- `src/smd/cl/sender/machine_sender.test.cpp`
- `docs/compiler_architecture.org`
- the existing DIV-0006, DIV-0008 and DIV-0022 records, `docs/divergences/README.md`, and the vector-template scope-decision record
- `checklist.md`, `step-brief-language.md`

Make any additional required file scope concrete before editing it.
User-defined macro functions belong to C5c.

## Satisfied dependencies

Declaration and source-order processing: architecture custom ID `213fb8c8-78cb-48bb-aef2-68f3170ec4e9`.
Datum expansion and storage: architecture custom ID `114eb762-0f63-4a15-a328-c8c029a3a02f`.
C5a source anchors for its eventual post:

- Inherited syntax roles: `macroexpand/expand.hpp`, `55ebbb23-ce83-4066-9ca9-1f74480c9f15`.
- Host conditional rewrites: `macroexpand/expand.hpp`, `b2207604-9847-458a-983e-c339953cf6de`.
- Source-order reindexing: `macroexpand/expand.hpp`, `054fa156-1b86-4415-9fd3-bd406d7e7bf8`.

## Design obligations

Expansion currently keeps the whole backquote family opaque; teach the role pass template depth and executable comma positions before rewriting it.
It also knows ordinary lambda-list initialization positions, declarations, LET/LET* bindings and SETQ pairs.
Generated source must retain I1 and I2; `detail::source_order` reindexes reachable nodes after a rewrite.
The convenience driver reserves at least 256 expansion nodes and keeps wider input capacities.
Each host macro occurrence consumes rewrite fuel; output and symbol storage failures diagnose.
The OR temporary uses an uninterned `OR-TEMP` identity and does not implement the public GENSYM counter protocol.

The driver retains one arena and machine heap across read/expand/elaborate/run of top-level forms.
Top-level PROGN propagates source-order evaluation; C5c must revisit expansion of definitions within that order before enabling user macros.
The elaboration-only driver path expands host macros but evaluates no proclamations.
The oracle evaluates source before printing and retains only the DIV-0035 optional-capture interpreter exception.
The sender still diagnoses final closures because its completion cannot carry their storage.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
