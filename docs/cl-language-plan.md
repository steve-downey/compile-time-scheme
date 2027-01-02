# Common Lisp language plan

- **Status:** ratified; the serial steps are specified below, and each step's execution brief is written from the merged result of the step before it.
- **Date:** 2026-12-01
- **Baseline:** `7a52584`, after the tree-retirement and reader-combinator series.
- **Authority:** [language scoping](cl-language-scoping.md), decisions D23–D26 and D32; [rebuild decisions](cl-rebuild-plan.md#2-decision-records), D12–D21.

The next implementation step makes functions usable as Lisp values.
The rest of the serial work adds ordinary lambda lists, lexical mutation and binding, special variables, and macros.
Each step extends the conformance corpus before extending the implementation.

This plan replaces the phase sketch in the language scoping note as the proposed execution order.
It leaves that ratified note intact, including D32's correction to the oracle policy.
The completed A/B-series files in `tmp/plan/` describe a different run; they must not be overwritten to prepare this one.

## 1. Starting point

The reader now uses `smd::kit::parser`.
The old front ends exist at `iteration/smdscheme-final` and `iteration/smdlisp-final`, and neither is a live build dependency.
DIV-0028's missing parser client has been dissolved.
None of those is work for this series to repeat.

The language gap survives those changes:

| Area | Current implementation | Consequence for this plan |
| --- | --- | --- |
| Reader | Strings, characters, numeric spellings, quote family and function quote are readable | Most spine work begins after reading |
| Core | `core_lambda` holds required parameters; `core_defun` installs it | Reuse the lambda representation, extending it when lambda lists need expressions |
| Values | Fixnum, character, symbol, string and cons alternatives | C1 adds callable values |
| Function bindings | `function_binding` holds a builtin operation or closure handle | Builtins and user functions both need first-class invocation |
| Closures | Heap records hold a core node and lexical environment | Capture already has storage; expression evaluation and invocation are missing |
| Lexical environment | Heap association list of binding pairs | Mutation must update a shared binding location |
| Elaboration | Atom traversal, inherited roles, short-circuiting emission | Extend those schemes; do not replace them with recursive visitors |
| Builtins | Eighteen entries in `eval/builtin.hpp` | Library growth follows callable values |
| Conformance | Source-in driver, channel-specific expectations, SBCL checks | Extend observations where a new semantic distinction cannot be expressed yet |
| Sender | Runs the same evaluator machine | Preserve the adapter rather than implementing the language twice |

These claims come from `core/ast.hpp`, `eval/{value,heap,environment,builtin,machine}.hpp`, `elaborator/elaborate.hpp`, and `conformance/{driver,corpus}.hpp`, under `src/smd/cl/` at the baseline above.
The current driver reads and elaborates all top-level forms before evaluation.
That ordering needs deliberate treatment once a macro definition changes how a later form expands.

## 2. Decisions carried forward

**D23 keeps C1 together.**
A callable value, a lambda producer, function lookup, `funcall` and `apply` land in one mergeable step.
An internal refactor may precede its final patch, but no separately landed step exposes half the channel.

**D24 puts expansion between reading and elaboration.**
Expansion produces datums and leaves the elaborator's three schemes responsible for core emission.
The expansion walk must know which positions are forms, names, lambda lists, and literal data.
Repeatedly expanding every list in an undifferentiated tree would expand quoted data and binding syntax incorrectly.
Expansion also needs a diagnosed resource limit; structural equality alone cannot stop a macro that produces a fresh larger form forever.

**D25 admits parallel work by dependency.**
The transition remains the merge of the completed macro phase, C5d below.
That merge opens a review of the later lanes' actual prerequisites and file ownership.
It does not establish that every later feature is independent merely because it appears in the same table.

**D26 puts the corpus first.**
Each implementation brief names source programs, specification provenance, and expected channels before code changes begin.
The cases are checked against SBCL, then shown to fail for the missing feature in `cl`, then made green.
Those red cases stay on the work branch until the complete step passes.

**D32 makes the retired implementation a source of programs.**
Before writing a lane's corpus entries, read its corresponding tests with `git show iteration/smdlisp-final:<path>`.
Take expectations from the specification or SBCL, including where the old test deliberately pinned a defect.
The relevant files are `src/smd/smdlisp/closure/eval_direct.test.cpp`, `closure/env.test.cpp`, `elaborator/elaborate.test.cpp`, and `macroexpand/expander.test.cpp` at that tag.
The conditions lane will need new examples: the pivot did not supply a condition system.

D12–D21 continue to govern representation, traversal, observations, lowering and posts.
Runtime handles remain independent of storage capacity.
Evaluation stays a small-step machine; calling a Lisp function from `funcall` must not introduce C++ recursion through a second evaluator.
Every new core tag needs an explanation of the semantics existing tags cannot express.

## 3. Serial steps

The C1–C5 identities come from the scoping note.
Suffixes split C2 and C5 at usable boundaries without changing those identities.
Every row includes a post, drafted and reviewed after the implementation merge under D20.
Post numbers are assigned from the actual series when the merge is prepared; this plan reserves none.

| Step | Depends on | Deliverable | Post subject |
| --- | --- | --- | --- |
| C1 — function-values | Completed reader series | Lambda values, `function`, `funcall`, `apply` | Functions become ordinary arguments and results |
| C2a — optional-and-rest | C1 | `&optional`, supplied-p and `&rest` | Argument binding can evaluate defaults |
| C2b — keyword-and-aux | C2a | `&key`, `&allow-other-keys`, `&aux` | One ordinary lambda-list binder |
| C3 — lexical-bindings | C2b | `let`, `let*`, `setq` and shared captured locations | Binding and assignment have different jobs |
| C4 — special-variables | C3 | Proclamation, global values, dynamic binding and restoration | Dynamic extent alongside lexical capture |
| C5a — expansion-pass | C4 | Datum expansion component and host conditional macros | Expansion becomes a pipeline stage |
| C5b — backquote-and-gensym | C5a | Nested backquote, splicing and uninterned symbols | Constructing forms without capturing names |
| C5c — macro-functions | C5b | `defmacro`, expansion environments and source-order visibility | Lisp functions produce the next form |
| C5d — macro-integration | C5c | Integrated corpus, remaining host macros, dependency review | What the completed spine supports |

### C1 — function-values

**Scope:** `core/`, `elaborator/`, `eval/`, `conformance/`, with sender tests where its completion interface is affected.
Add callable values for both builtin operations and closures, and evaluate `core_lambda` in expression position.
Support `(function name)`, `#'name`, `(function (lambda ...))`, and lambda expressions, keeping the variable and function namespaces distinct.
`funcall` and `apply` accept function designators; their symbol case resolves the function binding, while a captured function object denotes the function already obtained.
`apply` combines its preceding arguments with the elements of its final proper list.
Diagnose a non-callable designator, malformed argument list, arity failure and exhausted storage.

**Acceptance:** source programs pass a builtin as an argument, return a closure, invoke it after its creating call returns, and distinguish variable lookup from function lookup on the same name.
Include an immediately applied lambda, empty final `apply` list, explicit arguments before that list, and left-to-right argument evaluation.
Check that a closure's `return-from` denotes its lexically enclosing block activation, even when a same-named block surrounds the invocation.
The current name-only unwind target is insufficient for that case; C1 must give captured exits activation identity and diagnose invocation after the target's dynamic extent has ended.
Use a user-defined function for redefinition tests; redefining a standard Common Lisp function is not a portable SBCL witness.
Assert results at compile time and at runtime.
Close DIV-0025 only when both producers and both consumers work.

The closure must retain references to binding locations so C3 can add assignment without changing the meaning of capture.
Parameter bindings already provide a C1 witness for capture; `let` is not a prerequisite.
Document the lifetime of core storage, closure records and returned reports.
Do not return a callable handle whose owning heap has already died.

### C2a — optional-and-rest

**Scope:** lambda metadata in `core/`, role planning and lambda-list parsing in `elaborator/`, argument binding in `eval/`, and `conformance/`.
Add ordinary `&optional` parameters, their initialization forms and supplied-p bindings, followed by `&rest`.
Defaults evaluate when an argument is absent, in the environment containing earlier parameter bindings.
The binder must use machine continuations for those evaluations.
Compile-time evaluation of an init form, or evaluating all defaults in the caller's scope, would give the wrong language.

**Acceptance:** omitted and explicitly supplied `nil` are distinguishable through supplied-p; later defaults can use earlier parameters; rest lists preserve argument order and may be empty.
Test duplicate names, misplaced lambda-list keywords and wrong arities.
Apply the same binder to `defun` and anonymous functions.

### C2b — keyword-and-aux

**Scope:** the C2a components.
Complete ordinary lambda lists with keyword parameters, explicit keyword names, supplied-p, `&allow-other-keys`, and sequential `&aux` initialization.
Cover `&rest` combined with `&key`, repeated keyword arguments, unknown keywords, odd keyword tails, and call-site `:allow-other-keys` according to the standard.
Check observable evaluation order against SBCL.

**Acceptance:** one binder serves named functions, lambdas, `funcall` and `apply`; no path has its own reduced lambda-list implementation.
Close DIV-0024 for ordinary lambda lists.
Macro destructuring and `&whole`/`&environment` belong to C5c and are not claimed here.
Review parameter and argument limits against the ANSI minimums; the current `max_lambda_params` of 16 cannot support a claim of full ordinary lambda-list conformance.

### C3 — lexical-bindings

**Scope:** binding forms in `elaborator/` and `core/`, locations and continuations in `eval/`, and `conformance/`.
Add parallel `let`, sequential `let*`, and ordered `setq` pairs, including the empty cases and omitted initializers.
Lower bindings onto existing function machinery wherever the evaluation and scope rules agree.
Add a primitive core operation only for the mutation semantics no current form provides.

**Acceptance:** `let` initializers see the outer scope; `let*` initializers see preceding bindings; assignment updates the nearest lexical binding and returns the last assigned value.
Two closures over one parameter observe each other's writes after their creating call returns, while closures from separate calls remain independent.
The latter case can be written using lambda parameters and `list`, without local function forms.
For a name without a lexical binding, `setq` must use the symbol's global value binding, including establishing a previously unbound value.
It must not silently create a lexical binding.

### C4 — special-variables

**Scope:** symbol metadata in `symbol/`, declaration and definition handling in `elaborator/`, global and dynamic state in `eval/`, and `conformance/`.
Add `defvar`, `defparameter`, and binding of proclaimed special variables through function parameters, `let` and `let*`.
Handle local `(declare (special ...))` in supported body positions so the distinction is semantic rather than a spelling convention based on asterisks.
Recognize declarations as declarations, preserving the scope in which they apply.
`defvar` preserves an existing value and leaves a variable unbound when no initializer is supplied; `defparameter` evaluates and installs its initializer each time.

**Acceptance:** lexical capture and dynamic lookup disagree in the prescribed case; dynamic bindings restore on normal return, diagnosed error, and nonlocal exit through `unwind-protect`.
Binding an unbound special succeeds, then restores unboundness on exit, closing the DIV-0014 defect for the live implementation.
A fresh invocation cannot observe an abandoned dynamic binding from an earlier call.
Define how declarations and global proclamations are made visible across the driver's top-level processing before changing that processing.

### C5a — expansion-pass

**Scope:** new components under `src/smd/cl/macroexpand/`, their local CMake target, pipeline integration in `conformance/`, and host-macro corpus cases.
Add the datum-to-datum stage with an actual consumer: expand `when`, `unless`, `and`, and `or` into the supported core language's source forms.
Expansion must preserve evaluation count, short-circuiting, and the value of the selected form.
Use inherited roles or an equivalent scheme to distinguish executable positions from literal data and syntax.
Keep `quote` opaque; traverse executable lambda bodies and initialization forms under their proper environments.

**Acceptance:** quoted macro-looking lists survive untouched; nested executable forms expand; `or` evaluates a successful test exactly once.
Use fresh symbol identity where a temporary binding is needed.
The symbol table already supplies `make_uninterned`; the public Lisp `gensym` function follows in C5b.
Test expansion capacity and rewrite-limit diagnostics as well as successful expansion.
An unchanged program must still elaborate and evaluate through the same public driver.

### C5b — backquote-and-gensym

**Scope:** `macroexpand/`, the evaluator builtin surface needed by `gensym`, and `conformance/`; reader changes only where an executable witness requires missing syntax.
Implement backquote as expansion, with nested depth tracking, unquote and unquote-splicing.
This step covers list templates; vector templates remain diagnosed until executable vector storage lands, with that staging limit recorded as a scope decision.
The vectors lane closed that limit (DIV-0036).
Implement `gensym` using uninterned identities already supported by the symbol table.
Record the supported argument surface and diagnostics against the Common Lisp specification.

The current reader has no dotted-list syntax.
Add that syntax and its datum/printer representation in this step if the backquote corpus requires dotted templates; cover the change with the existing reader differential harness.
Do not mark full backquote complete while silently excluding those templates.

**Acceptance:** nested unquote reaches the correct depth, spliced expressions evaluate once, and generated temporary names cannot capture user bindings with the same print name.
Check semantic results against SBCL, since a backquote expansion's exact printed representation is implementation-dependent.
Address DIV-0006 and DIV-0008 for the newly executable surface; update DIV-0022 if dotted syntax lands.

### C5c — macro-functions

**Scope:** `macroexpand/`, macro bindings in `symbol/`, evaluation bridges in `eval/`, and top-level processing and observations in `conformance/`.
Implement `defmacro` with a distinct macro lambda-list front end, reusing ordinary argument-binding machinery where the rules agree.
Support destructuring, `&body`, `&whole` and `&environment` in their specified contexts; do not apply the ordinary lambda-list grammar unchanged.
Define the representation and supported use of an expansion environment without pretending it is an ordinary runtime lexical environment.
Evaluate a macro function through the authoritative evaluator, and convert its returned Lisp object to owned datum storage with checked capacities.

The pipeline must process macro definitions early enough that subsequent top-level forms can expand them.
Specify top-level `progn` processing and the availability of helper functions in that expansion environment, distinguishing this source evaluator's behavior from `compile-file` and `eval-when` semantics that are not yet implemented.
Macro definitions persist for the program, rather than resetting for each form as in DIV-0010's defect.

**Acceptance:** a definition is used in a later form and in a later macro expansion; a macro can return a macro call that needs another expansion; quoted calls remain data.
Include an expansion loop, exhausted datum storage, malformed macro output and failure inside a macro function.
No returned expansion borrows characters or cons cells from destroyed scratch storage.

### C5d — macro-integration

**Scope:** `macroexpand/`, affected elaboration and driver integration, `conformance/`, and the plan's dependency and divergence records.
Complete host `cond` and `case`, including single-evaluation rules and implicit sequencing.
Repair `(block nil ...)` as part of the affected elaborator role handling, closing DIV-0023; every executable macro regression must have a language-level witness.
Rerun the full spine corpus through the integrated pipeline and verify that macroexpansion has not changed non-macro programs.

**Acceptance:** record which portions of the retired pivot's language surface now have independently checked witnesses, and which still belong to later lanes.
The spine does not by itself close parity: nonlocal control and multiple values remain below.
Review later lane prerequisites against the resulting representation, then write their separate briefs and file-ownership rules before dispatch.

## 4. Later lanes and their admission criteria

These are milestones for subsequent decomposition, not additional unchecked worker steps.
The scoping note's broad fan-out cannot serve as an assertion of independence for an unspecified condition system, numeric representation or package model.

| Lane | Required decisions or landed work beyond the spine | Acceptance direction |
| --- | --- | --- |
| Nonlocal control | Target identity and dynamic extent for catches and lexical tags | `catch`/`throw`, `tagbody`/`go`, nested targets and cleanup order |
| Multiple values | Capacity-free result bundle and single-value contexts | `values`, binding, zero values, discarding secondary values, and bundles preserved through exits; ANSI minimum capacity |
| Conditions and restarts | Handler/restart extent, signaling without unwinding, interaction with multiple values and nonlocal control | Resumption and transfer are distinct; cleanups run on transfer, not merely on signaling |
| Numeric tower | Representation and cross-type arithmetic/equality policy | Separate float, ratio and bignum steps after shared policy is fixed |
| Sequence library | Required sequence carriers and callable protocol | List operations first; string/vector operations wait for their carriers |
| Strings and characters | Character repertoire, comparison, mutation and string identity | Executable semantics beyond readable spelling |
| Packages | Package-qualified reading and package-aware symbol identity | Preserve Lisp-2 slots and uninterned identity while replacing the single-package restriction |
| Places and SETF | How a place names its store without setf function names, and how strings and vectors change | SETF of variables, conses, vectors and strings, each subform once and in order |
| Images and running later | What an image is and what has run when one is built. This evaluator runs every top-level form as it processes it, so a finished program's report is the image, and running later is a call to a function in it. COMPILE-FILE, EVAL-WHEN and load time are not decided here | A function defined in a constant evaluation is called at run time and returns what the compiler computes for the same call; then storage that grows; resuming with more source and linking each need a decision of their own |

Each lane must state whether it needs another lane's unlanded work.
For example, a restart interface returning multiple values must either wait for that bundle or have an explicitly bounded first step that does not promise it.
Shared edits to `eval/value.hpp`, `eval/machine.hpp`, `core/ast.hpp` or symbol identity also require an integration order even when two language features are semantically independent.
CLOS, `loop` and `format` remain downstream milestones, as in the ratified scope.

### 4.1 Review after C5d

This review was made against the C5d representation, on the `cl-macro-integration` branch.

**The retired pivot's language surface.**
The pivot recognized nineteen special operators and six host macros, plus DEFMACRO and backquote, at `iteration/smdlisp-final`.
The table, updated as later lanes land, records which now have an independently checked witness in `cl`: a corpus case checked at compile time and against SBCL.

| Pivot surface | `cl` | Witness |
| --- | --- | --- |
| QUOTE, IF, PROGN, FUNCTION, LAMBDA, DEFUN | executable | base corpus; C1 `function_values` |
| LET, LET*, SETQ | executable, with shared captured locations | C3 `lexical_bindings` |
| DEFVAR, DEFPARAMETER | executable, with dynamic binding and restoration | C4 `special_variables` |
| BLOCK, RETURN-FROM | executable, any symbol as a name, activation identity | C1; C5d `macro_integration` |
| UNWIND-PROTECT | executable | base corpus; C4 restoration cases |
| WHEN, UNLESS, AND, OR | host macros | C5a `host_conditionals` |
| COND, CASE | host macros | C5d `macro_integration` |
| DEFMACRO, backquote | executable; DIV-0037 limits | C5b `backquote_gensym`; C5c `macro_functions` |
| CATCH, THROW | executable, dynamic tags compared with EQ | `nonlocal_control` |
| TAGBODY, GO | executable, lexical tags with activation identity | `nonlocal_control` |
| MULTIPLE-VALUE-BIND | host macro over MULTIPLE-VALUE-CALL; values survive exits | `multiple_values` |

`cl` also has lambda-list keywords, `funcall`, `apply`, `gensym` and RETURN, which the pivot lacked.
It also has conditions, which the pivot lacked entirely: SIGNAL, ERROR, WARN, HANDLER-BIND, HANDLER-CASE and IGNORE-ERRORS over thirteen standard types, witnessed by `conditions`, with the limits DIV-0040 records.
Restarts complete that lane: RESTART-BIND, RESTART-CASE, WITH-SIMPLE-RESTART, INVOKE-RESTART, CERROR and the standard restart functions, witnessed by `restarts`.
The pivot's sender backend has a successor that runs the same machine; it is not a second implementation.

**Shared representation.**
Every lane below touches at least one of four shared files.

- `eval/machine.hpp` holds the frame variant, `k_block` with its activation number, `k_protect`, and the single-payload `unwind{name, payload, activation}`.
- `eval/value.hpp` holds the value variant: fixnum, character, symbol, string, cons and function.
- `core/ast.hpp` holds the core tags.
- The symbol table holds a value, a function and a macro slot per symbol, with uninterned identities.

Two lanes that change the same file cannot be merged in either order without an integration step.
The rule is therefore one lane at a time in `eval/machine.hpp`.

**Dependency order.**

1. **Nonlocal control** comes first.
   It extends the frame variant and the unwind record that every later control feature passes through.
   CATCH needs a dynamic tag search; TAGBODY and GO reuse the block's activation identity for lexical tags.
   It depends on nothing unlanded.
2. **Multiple values** follows nonlocal control.
   A result bundle has to survive every exit, so it changes the unwind payload that nonlocal control will have just extended.
   Its single-value contexts are every place the machine now takes one value.
3. **Conditions and restarts** follow both.
   Handler and restart extent is dynamic extent, transfer is a nonlocal exit, and several standard restarts return multiple values.
   The lane must name a bounded first step if it starts before multiple values lands.
4. **Numeric tower**, **strings and characters**, and **packages** are independent of the three above at the language level.
   Each changes `eval/value.hpp` or symbol identity, so each needs its own slot in the integration order rather than running in parallel with another value change.
5. **Sequence library** waits for the carriers it operates on: lists now, strings and vectors after their lanes.
6. **Places and SETF** follows the carriers whose places it stores into: conses, strings and vectors.
   It was added after the strings and vectors lanes, when DIV-0042 and DIV-0043 were both waiting on it.
7. **Images and running later** is outside the language's own order, and needs no other lane's unlanded work.
   Its first step adds a call into a finished program, `conformance::call_function`.
   Of the four shared files it changes only `eval/machine.hpp`, by two members that let a machine go on from another's count of activations.
   Its storage step changes `eval/heap.hpp` and the machine's use of it, so that step takes a slot of its own in the integration order.
   In `eval/machine.hpp` it adds a field to `limits` and chooses the heap and the frame stack by it; no step of the machine changes.
   Its call in place, `conformance::call_function_in_place`, changes none of the four.
   A growing machine's first block of frames is then made small, which is one constant and one function in `eval/machine.hpp`.
   `docs/backlog/BL-0019-lisp-images-at-run-time.md` holds what was measured and what is undecided.

**File ownership.**
A lane's brief names its files.
`eval/machine.hpp`, `eval/value.hpp`, `core/ast.hpp` and `symbol/symbol_table.hpp` belong to one lane at a time, in the order above.
`conformance/corpus.hpp` is shared by appending: each lane adds its own table and registers it in `corpus.test.cpp` and `sbcl_differential.test.cpp`.
`docs/divergences/README.md` is shared by appending rows.

Conditions and restarts are complete.
The sequence library's two list steps are implemented, and its functions take strings and vectors.
Both steps of strings and characters, executable characters and strings and then the sequence functions on strings, are implemented.
The first step of vectors, simple vectors as values and as sequences, is implemented.
Both steps of places and SETF, SETF of the built-in places and then the macros that read and write a place, are implemented, so strings and vectors can change.
The sequence functions that change a sequence in place, FILL, REPLACE, the NSTRING- case conversions, SORT and NREVERSE of strings and vectors, and PUSHNEW, are implemented.
The first step of the numeric tower fixed the shared numeric policy and completed integer arithmetic on fixnums.
The second added bignums, so integers have no size limit, and the third added ratios, so `/` of integers gives the exact quotient.
The fourth added the integer functions, GCD, LCM, ISQRT, EXPT, SIGNUM and the bit functions, for integers of any size.
The fifth added floats, SINGLE-FLOAT and DOUBLE-FLOAT, the last numeric type, with contagion and exact comparison.
A printer of values followed, outside the lanes above: PRIN1-TO-STRING, PRINC-TO-STRING, WRITE-TO-STRING and FORMAT to a string, which closes the printer items DIV-0046 and DIV-0048 record.
The float functions that DIV-0048 listed as absent followed: FFLOOR and its relatives, SQRT, EXP, LOG, the trigonometric and hyperbolic functions, DECODE-FLOAT and its relatives, the float constants, and COERCE to the number types.
The sequence library came back for MAP, MAP-INTO, COERCE between sequence types, EQUALP, and TYPEP and TYPE-OF of the sequence types.
Streams start with string output streams: WITH-OUTPUT-TO-STRING, the printing functions and FORMAT write to a string stream, and `*standard-output*` is one (DIV-0051).
Iteration and local functions come next, briefed in `step-brief-language.md`: DOTIMES, DOLIST, DO, simple LOOP, FLET and LABELS, which `cl` does not have yet.
The others are written when the lane before them merges, from the representation it leaves.

## 5. Conformance and verification

The current corpus can observe fixnums, booleans, an unspecified symbol, diagnosed errors, and fixnum-carrying unwinds.
The SBCL differential checks scalar expected text against SBCL; it does not run `cl` and SBCL side by side for every case or compare all completion channels.
Record those limits when reporting evidence.

Prefer scalar observations of a new feature when they are sufficient: invoke a returned function and observe its integer result, for example.
Extend the driver and expectation vocabulary when heap structure, multiple values or condition identity is the claim being tested.
Never compare implementation-specific function printing, uninterned names or condition messages as portable answers.
Retain provenance for adapted `ansi-test` cases and spec-derived cases.

These representative witnesses were checked with SBCL 2.2.9.debian while drafting this plan.
They are seeds for the owning step's corpus, not evidence that `cl` implements them already.

| Owner | Source | Result |
| --- | --- | --- |
| C1 | `(apply #'+ 1 2 (list 3 4))` | `10` |
| C1 | `(block done (+ 100 (funcall (lambda (f) (block done (funcall f))) (lambda () (return-from done 42)))))` | `42` |
| C2a | `(funcall (lambda (&optional (x 5 supplied)) (if supplied (if x 1 2) 3)) nil)` | `2` |
| C3 | `(funcall (lambda (pair) (+ (funcall (car pair) 7) (funcall (car (cdr pair))))) (funcall (lambda (x) (list (lambda (y) (setq x y)) (lambda () x))) 0))` | `14` |

Every step runs `make compile`, `make test`, `make lint`, and `make test-matrix`.
Report the Debug (`-O0`) and Asan (`-O3`, address/undefined/leak sanitizers) legs separately.
Run `make compile-headers` for public-header changes and `scripts/verify-transclusions.sh` for the anchors and architecture record.
SBCL must actually run for a conformance claim: record its version, the comparisons made and any unsupported observations.
A missing oracle is a reported verification gap even if the current test runner treats it as a skip.

Use an isolated program and symbol table for each corpus case, keeping all forms of that case in source order.
Include capacity failures, closure lifetime and cleanup paths where the step changes them.
Use compile-time tests for constexpr contracts and runtime sanitizer coverage for storage lifetimes.
The sender adapter gets representative completion tests when an outcome changes; it does not become a second language implementation.

## 6. Divergence ownership and excluded repairs

| Record | Owner in this plan |
| --- | --- |
| DIV-0025, functions not executable | C1 |
| DIV-0024, required-only lambda lists | C2a/C2b for ordinary functions; C5c handles macro lists |
| DIV-0014, binding unbound specials | C4 |
| DIV-0006, macro temporary capture | C5a establishes fresh identity; C5b/C5c exercise it from Lisp |
| DIV-0008, nested backquote | C5b |
| DIV-0010, macro scope and lambda-list limits | C5c, disposition recorded separately for defect and scope portions |
| DIV-0022, dotted syntax | C5b where required by the backquote surface |
| DIV-0023, block named `nil` | C5d |
| DIV-0021, exit scope | C1 tests captured block activation identity; later nonlocal control covers tag scope |
| DIV-0011, uncaught throw; DIV-0019/0020, multiple values | Closed for `cl` except NTH-VALUE and MULTIPLE-VALUE-SETQ: DIV-0011 by the conditions lane, DIV-0019 and the cap half of DIV-0020 by multiple values |
| DIV-0027, diagnostic positions | Still open; a separate cross-pipeline change requiring a span design |

Historical records describe the iteration in which they arose.
An implementation step appends a dated disposition stating what is now supported in `cl`; it does not rewrite a record to imply the old implementation was fixed.
Keep tests that pin accepted scope limits only while those limits remain; never turn an inherited defect into a required result.

BL-0003's implicit-block optimization and BL-0004's forwarding-shim removal remain separate work.
Neither is a prerequisite for making a function callable.
Export/install coverage, generated documentation, prose cleanup, and generic Monad capture policy are also outside the language spine.
If an implementation finds one is a real blocker, name the failing witness and amend the step before broadening it.

## 7. Execution and posts

The next preparation is a bounded C1 brief naming exact files, architecture anchors, acceptance cases and merge criteria.
The scope columns above identify components for planning; they do not replace that file-level contract.
Prepare the next brief from the merged result, keeping future representation guesses out of the current worker's reading set.
Do not require every worker to reread this plan.

Each line of work has its own branch, worktree and build directory.
The `main` checkout stays on `main`.
Keep the execution tracker versioned with the run, so completed steps cannot disappear when a worktree is removed.
Before dispatching a brief, execute its path checks and read-only spot checks against the actual base revision; record a fresh baseline rather than carrying forward A/B-series timing or test counts.

At the implementation merge, new UUID anchors must exist around the regions the post will discuss.
Record durable facts in `docs/compiler_architecture.org`, update the checklist, and rewrite the brief forward.
The implementing agent stops before drafting the post.
A fresh drafter reads the merged diff, message and retired brief; a second clean agent reviews its prose with the voice skill.
Tagging and pushing follow the repository's authorization policy; a plan entry supplies no new push authorization.
Track code acceptance and post completion separately so a checked implementation does not hide an undelivered post.

## 8. Questions to resolve at their consuming step

- **C1:** how callable values refer to builtins and closures, and which owner keeps an escaping closure's code and heap alive.
- **C2a:** where parameter init forms live in the core tree, and how the machine resumes binding after one completes.
- **C4:** how declaration scope and special proclamations are represented without reinterpreting already compiled lexical references.
- **C5a:** expansion storage limits, rewrite fuel and the scheme that carries syntactic roles.
- **C5b:** dotted datum representation and its printer/oracle consequences.
- **C5c:** macro lambda-list coverage, expansion environments, and the precise top-level evaluation contract.
- **After C5d:** the real dependency graph for conditions, result bundles, numeric carriers and packages, with a separate integration order for shared files.

Each answer belongs with its first executable witness.
An unresolved answer in this table is a design obligation for the named step, not permission to silently narrow its acceptance criterion.
