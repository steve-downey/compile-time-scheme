# Backlog

Identified-but-unscheduled work.
One file per item, `BL-NNNN-short-title.md`, written from `TEMPLATE.md`.

## What this is for

An item lands here when it is a real, argued idea that nobody has committed to doing.
The point is to keep such ideas out of two places they do not belong.

**Root-level plan files.**
A `plan-*.md` at the repo root reads as an active plan.
`plan-refactor-arena-box.md` sat there for two months after its content had already shipped, unreferenced by any doc, still naming the pre-pivot `src/smd/schemepoc/` paths.
Anything not on `checklist.md` is not a plan.

**`TODO` comments in source.**
`AGENTS.md` forbids vague TODOs.
A backlog file is where the argument goes instead, so the code stays clean and the reasoning survives.

## What this is not

- **Not a plan.**
  `checklist.md` is status; `docs/cl-rebuild-plan.md` is the active plan.
  Nothing here is scheduled until an item says which step took it, and an item may be closed as declined.
- **Not an agent read path.**
  Not in any tier of the `AGENTS.md` reading contract.
  A worker agent working a step should never open this directory; it is read when *deciding* what to schedule, not when executing.
- **Not a divergence record.**
  `docs/divergences/` records what the implementation *did* differently from an authority, and classifies each as `defect` or `scope-decision`.
  Backlog items record what the implementation has *not done yet*.

## Rules

- State each item's blast radius against the current tree.
  `src/smd/cl/**` is the only tree; `src/smd/smdscheme/**` and `src/smd/smdlisp/**` were deleted from trunk at step A3 (D32) and are frozen at the tags `iteration/smdscheme-final` and `iteration/smdlisp-final`.
- Refine an item in place.
  Do not append status logs to it.
- Promoting an item: add a step to `checklist.md` and the plan, then record the step in the item's status line.
  Delete the file once the step merges — `git log` is the history.
- An item nobody will do should be closed as `declined` with a reason, not left open indefinitely.

## Items

| ID | Title | Status |
| --- | --- | --- |
| [BL-0001](BL-0001-elaborator-as-fold-fix-algebra.md) | Rewrite the elaborators as `fold_fix` algebras | landed — R1 deleted `fold_fix`, R3 shipped the schemes, R4 the elaborator |
| [BL-0002](BL-0002-compile-time-arena-sizing.md) | Size the node arena from a compile-time measurement | closed — superseded by D14, checked 2026-08-23 |
| [BL-0003](BL-0003-implicit-block-elision-as-a-cata.md) | Elide a `defun`'s implicit block by a `cata`, not an evaluator case | open — R6 landed and did not force it; revisit condition restated 2026-08-23 |
| [BL-0004](BL-0004-retire-the-cl-foundation-forwarding-shims.md) | Retire the eighteen `cl/foundation` forwarding shims left by R8 and the Monad typeclass | open — for removal, but not while the kit boundary could still move |
| [BL-0005](BL-0005-export-live-trees-and-turn-testinstall-green.md) | Export `kit` and `cl`, re-point `installtest/`, turn `make testinstall` green | open — postponed out of the combinator plan; `testinstall` now exits 0 with zero installed tests, which is worse than red |
| [BL-0006](BL-0006-printer-missing-from-generated-docs.md) | Add `cl/printer` to `mrdocs.yml`'s input roots and `antora.yml`'s namespaces | open — fell between A3's and A4's scopes; nothing red, docs silently incomplete |
| [BL-0007](BL-0007-sender-v-comment-cites-a-retired-rule.md) | `cl/sender/sender_v.hpp`'s comment justifies itself by the never-edited rule D32 retired | open — one sentence; for whatever step next edits `cl/sender/` |
| [BL-0008](BL-0008-lint-autofix-lands-unstaged.md) | `make lint`'s auto-fixing hooks pass on the rerun, so their repairs miss the commit | open — three occurrences in one fan-out; wants a guard, not another warning |
| [BL-0009](BL-0009-alternative-kit-membership.md) | Decide whether `alternative` still belongs in the kit, given nothing uses it | open — filed as BL-0008 and renumbered 2026-09-11; BL-0008 was already taken on `cl-parser-combinators` |
| [BL-0010](BL-0010-derive-monad-fmap-captures-by-reference.md) | `derive_monad`'s derived `fmap` captures by reference, which dangles for a deferred instance | open — no in-tree caller can reach it; `parser<F>` can, and overrides it |
| [BL-0011](BL-0011-a-skipped-oracle-reads-as-a-passing-one.md) | Make a skipped SBCL oracle distinguishable from an agreeing one, and record which build agreed | open — a green matrix currently means either forty-six comparisons or none |
| [BL-0012](BL-0012-plan-spot-checks-ship-unexecuted.md) | Execute every path and spot-check command in a plan before dispatching its first worker | open — seven instances in one fan-out, none found by the plan's author |
| [BL-0014](BL-0014-posts-cite-internal-identifiers.md) | Take step names, decision numbers and divergence numbers out of the posts' running text | open — scheduled after the Phase B merge; scope question to settle first |
| [BL-0015](BL-0015-per-step-number-reservations.md) | Stop reserving divergence and blog-phase numbers per step before the step knows it needs them | open — split out of the step-slug work; four unspent divergence numbers read as four missing records |
| [BL-0016](BL-0016-standard-name-lookup.md) | Stop looking up the standard operator names by linear search for every top-level form | open — the index first, now; the fixed ids with BL-0021's table. 7.8M of the 8.7M operations the program `1` costs |
| [BL-0017](BL-0017-lambdas-in-requires-clauses.md) | Take the lambdas out of four `requires`-clauses in `kit/foundation` | open — to be done now, straight to `main`; a module build rejects all four |
| [BL-0018](BL-0018-compile-the-pipeline-once.md) | Compile the pipeline once, as a compiled entry point or a wrapper module, and let test units call it | open — the compiled entry point is in, with one caller, and the build is no shorter until there is a second; the module later, and it needs BL-0017 |
| [BL-0019](BL-0019-lisp-images-at-run-time.md) | Resume a program from a finished image, at compile time or at run time, and decide what linking two means | open — admitted as a lane; a function in an image built by the compiler is called at run time, with storage that grows, in the image itself and with strings and lists as arguments; nothing is reclaimed; resume and linking are undecided |
| [BL-0020](BL-0020-core-node-size.md) | Move lambda lists out of the core node, which they make 2.6 KB wide | open — costs little until an image is carried at run time; wait for BL-0019 |
| [BL-0021](BL-0021-algorithms-check-adoption.md) | Act on the `algorithms-check` survey: nine markers, sixteen loops, and one table for the builtins' switches | open — `make algorithm-checks` runs the checks locally, with no gate; a builtin's row states its arity and families; the markers, the loops and the rest of the table are still to do, and the table wants BL-0016's fixed ids |
