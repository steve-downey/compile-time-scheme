# Divergences

One record per deliberate divergence from ANSI Common Lisp, from the active plan, or from a project rule.
Written from `TEMPLATE.md`.
The docs are append-only: a correction is appended with a date, never edited in place (see DIV-0015's appended correction for the established form).

## Related documents

Three documents describe this same set of divergences and answer different questions.
They are separate on purpose.

- **This file** — classification and engineering triage.
  Answers: may a test pin this?
- `../cl-limitations.md` — thematic and user-facing, organised by what broke rather than by when it was decided.
  Answers: my program misbehaved, is that a known limitation?
  It is the behavioural baseline the rebuild must beat.
- `../compiler_architecture.org` — the design record, by UUID anchor.
  Answers: why does the pipeline have this shape?

The `DIV-*.md` files are the primary sources.
All three of the above summarise; none replaces them.

## Classification

Added by phase R0 of `docs/cl-rebuild-plan.md` (2026-07-31).

The classification lives here rather than in each doc's header because the docs are append-only and rewriting twenty headers would be exactly the kind of in-place edit that rule exists to prevent.
Docs carrying a `defect` classification have had a short dated note appended to them; the rest are unchanged.

Five classes:

- **`defect`** — behaviour that is wrong, not a chosen limit.
  Includes anything ANSI-nonconforming that was accepted because the fix was out of a step's scope.
  **A test must never pin a defect.**
  Per D16, a test that asserts defective behaviour is an anti-specification: it makes the fix cost a test deletion, which is backwards.
- **`scope-decision`** — a deliberate limit on what the project implements.
  A test may pin one, because the behaviour is intended.
- **`artifact-of-D1`** — existed only because the `smdscheme` freeze blocked the obvious fix.
  Closes under D11 (`docs/cl-rebuild-plan.md`).
- **`toolchain`** — an external compiler or tool defect, not this project's.
- **`process`** — about workflow or tooling, with no bearing on the object language.

| Doc | Subject | Class | Disposition under the rebuild |
|---|---|---|---|
| DIV-0001 | single package, uppercase fold only | `scope-decision` | permanent (D7); partly reconsidered by D12, since a package is a symbol table |
| DIV-0002 | `eq` and `eql` conflated | `scope-decision` | closes under D12 — `eq` becomes id identity |
| DIV-0003 | whole-token atom classification | `scope-decision` | **correct ANSI behaviour; must not be regressed** in R3 |
| DIV-0004 | orgit transclusion worktree path | `process` | already resolved, then superseded by tag pinning; it is the evidence D1 is obsolete |
| DIV-0006 | reserved temp names instead of `gensym` | `defect` | Closed for live host macros at C5b; COND/CASE require fresh identities at C5d |
| DIV-0007 | datum arena is caller-owned | `defect` | dangling-view lifetime design; closes under D12 |
| DIV-0008 | nested backquote has no depth tracking | `defect` | Closed for live list templates at C5b, and for vector templates by the vectors lane (DIV-0036) |
| DIV-0009 | recursive `defun` unsupported | `defect` | **the headline defect**; closes under D12, witnessed in R5 |
| DIV-0010 | `defmacro` scope and lambda list | mixed | per-form scope `defect` closed for `cl` at C5c; remaining macro limits are DIV-0037 |
| DIV-0011 | uncaught `throw` runs cleanups | `scope-decision` | closed for `cl` by the conditions lane: the throw signals `control-error` before unwinding; archived iterations unchanged |
| DIV-0012 | `source_literal` copied not shared | `artifact-of-D1` | closes under D11 |
| DIV-0013 | constexpr null compare under `-fsanitize=null` | `toolchain` | GCC defect; re-verify against the current trunk in R1 |
| DIV-0014 | binding an unbound special is an error | `defect` | Closed for live `cl` at C4; archived iterations unchanged |
| DIV-0015 | sender backend has no constexpr twin | `scope-decision` | accepted-permanent and structural; D17 makes it a reason to decouple backends |
| DIV-0016 | `mendler_para` re-derived locally | `artifact-of-D1` | closes under D11; `fold_fix` is deleted in R1 |
| DIV-0017 | sender backend does not cover L20 | `scope-decision` | subsumed by D17 — backends may lag |
| DIV-0018 | sender backend rejects multiple values | `scope-decision` | subsumed by D17; diagnosed, never a wrong answer |
| DIV-0019 | escapes carry one value, not multiple | `defect` | closed for `cl` by the multiple-values lane; archived iterations unchanged |
| DIV-0020 | multiple-value operator set and cap | mixed | in `cl` the cap is 20, closing the `defect`; NTH-VALUE and MULTIPLE-VALUE-SETQ remain a `scope-decision` |
| DIV-0021 | same-named inner exit scope shadows permanently | `defect` | closed for `cl` by the nonlocal-control lane; archived iterations unchanged |
| DIV-0022 | reader has no dotted-pair consing-dot syntax | `scope-decision` | Closed for live `cl` at C5b; reader/printer differential coverage added |
| DIV-0023 | `(block nil ...)` is diagnosed, not accepted | `defect` | closed for `cl` at C5d; any symbol names a block |
| DIV-0024 | ordinary and macro lambda lists implemented | `scope-decision` | ordinary lists closed by C2b; macro lists closed by C5c |
| DIV-0025 | `lambda`/`#'f`/`funcall`/`apply` not executable | `scope-decision` | C1 implements the direct-language channel; see the dated disposition for the sender result-ownership limit |
| DIV-0026 | GCC trunk r16-8246 misfolds memchr-lowered `find` | `toolchain` | GCC defect; keep the predicate-search workaround in `reader/number.hpp` |
| DIV-0027 | elaborator/evaluator diagnostics carry no source position | `scope-decision` | needs a position/span column on `tagged_tree`; reader and foundation work |
| DIV-0028 | parser combinator layer has no `cl` client | `process` | **dissolved 2026-09-11 (B8)**, not closed; B1–B7 put `cl`'s reader on `smd::kit::parser`. The two copies the "third client" counted are `smdscheme`'s `parser/`, deleted from trunk at A3, and `compile-time-forth`'s, which was never in this repository — corrected 2026-09-16, the 2026-09-11 note read them as three front ends here. One real client is the point, not a shortfall |
| DIV-0029 | superseding a ratified decision | `process` | accepted-permanent; establishes the pattern D32 (`docs/cl-language-scoping.md`) follows |
| DIV-0034 | `sbcl_differential.test.cpp` validates the corpus, not `cl` | `process` | accepted-permanent; the reader-layer differential the name promised lands separately, in `conformance/reader_differential.test.cpp` (A4, broadened A5) |
| DIV-0035 | SBCL 2.2.9 copies a parameter captured by an optional default | `toolchain` | C3 uses the interpreter for this witness; `cl` retains shared locations |
| DIV-0036 | vector backquote templates await value storage | `scope-decision` | closed by the vectors lane: a vector template applies VECTOR to the list it builds |
| DIV-0037 | top-level DEFMACRO, source-data expansions, no keyword destructuring | `scope-decision` | diagnosed per C5c; may be pinned |
| DIV-0038 | SBCL compiles a top-level `progn` as one unit | `toolchain` | the SBCL differential runs every form under SBCL's interpreter |
| DIV-0039 | malformed COND and CASE clauses are diagnosed | `scope-decision` | SBCL warns for some; revisit if a program needs that reading |
| DIV-0040 | condition system is a fixed set of standard types, without restarts | `scope-decision` | no DEFINE-CONDITION, compound type specifiers or debugger; TYPEP of the number types and, since 2026-12-30, the sequence, symbol, character and function types, and since 2026-12-31 the stream types; restarts since 2026-12-13, without condition association, reports or machine-established restarts; some machine errors stay unsignaled; may be pinned |
| DIV-0041 | list operations take lists only, and a subset of the library | `scope-decision` | strings and vectors are sequences since 2026-12-24 and 2026-12-25, except to SORT; MAP, MAP-INTO and COERCE since 2026-12-30; many sequence functions absent; improper lists rejected before a walk; may be pinned |
| DIV-0042 | characters are bytes with ASCII meaning, and strings do not change | `scope-decision` | 256 codes, only ASCII letters and digits; SETF of CHAR since 2026-12-25, and FILL, REPLACE and the N- case conversions since 2026-12-26; a literal is fresh each evaluation; strings are simple, and sequences since 2026-12-24; may be pinned |
| DIV-0043 | vectors are simple, of one dimension, and do not change | `scope-decision` | SETF of SVREF and AREF since 2026-12-25, and FILL, REPLACE and in-place SORT and NREVERSE since 2026-12-26; EQUALP, MAP, COERCE and the vector types since 2026-12-30; no fill pointers, specialized or adjustable arrays; a literal is fresh each evaluation; reads walk a list; may be pinned |
| DIV-0044 | SETF stores only into the built-in places, through functions a program can see | `scope-decision` | no setf functions, DEFSETF or macro places; no DEFINE-MODIFY-MACRO; store builtins are visible; malformed SETF fails at expansion; stores into literals allowed; may be pinned |
| DIV-0045 | fixnum arithmetic outside `int` is undefined | `defect` | closed 2026-12-26: every integer result is computed wide and checked, and one outside the fixnum range signals an `arithmetic-error` (DIV-0046) |
| DIV-0046 | integers stop at the fixnum range, and `/` gives no ratios | `scope-decision` | items 1, 3 and 4 closed 2026-12-27 by bignums, item 2 closed 2026-12-28 by ratios, item 6 narrowed 2026-12-28 by the integer functions and by floats and 2026-12-29 by the printer; still open: no compound numeric type specifiers, BOOLE and the byte functions absent; may be pinned |
| DIV-0047 | bignums live in a fixed pool, and the fixnum constants are not constant variables | `scope-decision` | the digit pool and the ratio list are never reclaimed and a full one is a plain error; MOST-POSITIVE-FIXNUM and MOST-NEGATIVE-FIXNUM can be assigned and bound; literals are at most 64 characters; may be pinned |
| DIV-0048 | floats have no complex results, no printer and few float functions | `scope-decision` | item 2 closed 2026-12-29 by the printer; a complex result of EXPT, SQRT, LOG, ASIN or ACOS is a plain error; `*read-default-float-format*` and the complex functions absent; COERCE to the sequence types and CHARACTER since 2026-12-30, other types a plain error; an overflowing literal fails when evaluated; a double result of a C library function may differ from SBCL in the last place; may be pinned |
| DIV-0049 | the printer writes strings only, with a subset of FORMAT | `scope-decision` | no streams until 2026-12-31, and since then string output streams only (DIV-0051); FORMAT to a string is an error; only `*print-base*` and `*print-radix*`; no pretty printer but quote abbreviations; a circular list fails; FORMAT has eleven directives and no modifiers; unreadable objects have no identity; characters above 127 by code; bars for numbers, not potential numbers; may be pinned |
| DIV-0050 | TYPE-OF answers plain type names | `scope-decision` | FIXNUM, BIGNUM, SIMPLE-STRING, SIMPLE-VECTOR, CHARACTER, FUNCTION and STRING-STREAM where SBCL answers more precisely; every answer is one TYPEP knows; may be pinned |
| DIV-0051 | the only streams are string output streams | `scope-decision` | no other kind of stream; `*standard-output*` is a string output stream and nothing reaches a terminal; `t` designates `*standard-output*`; a non-stream binding fails at the write; a closed stream signals a plain error; WITH-OUTPUT-TO-STRING closes its stream and takes no string; no FORMAT to a string; EQUALP of streams is identity; TYPE-OF is STRING-STREAM; may be pinned |
| DIV-0052 | no iteration macros and no local functions | `defect` | closed 2027-01-01 for DOTIMES, DOLIST, DO, DO*, the simple LOOP, FLET and LABELS; no extended LOOP, MACROLET or SYMBOL-MACROLET; a local function does not shadow a user macro (defect); a local function may have a standard function's name |

There is no DIV-0005; the number was never issued.
There are no DIV-0030 through DIV-0033 either; DIV-0034 is the next number issued after DIV-0029.

## Tests that pin a defect

These assert defective behaviour and must not be carried into `src/smd/cl/`.
Under D16 they are anti-specifications.
They stay untouched in `src/smd/smdlisp/**`, which is frozen as a behavioural oracle and is never edited.

| Test | Divergence |
|---|---|
| `EvalDirectTest - SameNamedInnerScopeShadowsForTheRestOfTheBody` | DIV-0021 |
| `EvalDirectTest - MoreValuesThanMaxValuesIsDiagnosed` | DIV-0020 (the cap half) |
| `EvalDirectTest - DynamicBindingOfUnboundSpecialIsDiagnosedError` | DIV-0014 |
| `CpsCodeTest - DynamicBindingOfUnboundSpecialIsDiagnosedError` | DIV-0014 |

By contrast, `ReturnFromOfDeadBlockIsDiagnosedError` and `GoToAFinishedTagbodyIsDiagnosed` pin D5 — one-shot, upward-only exits with a diagnosed dead exit — which is the project thesis rather than a limitation.
Those carry over.

## Rules

- Classify every new divergence on creation.
- A `defect` needs a revisit condition that is a fix, not an acceptance.
- If a divergence would be `defect` but for a decision record that makes the behaviour intended, cite the decision record and classify it `scope-decision`.
- Update this table when a doc is added, and when the rebuild closes one.
