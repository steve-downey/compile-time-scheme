# DIV-0040: the condition system is a fixed set of standard types, without restarts

- **Status:** open
- **Date:** 2026-12-12
- **Step:** conditions-and-restarts, first step (`step-brief-language.md`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, chapter 9

## What diverged

`cl` signals and handles conditions of thirteen standard types: `condition`, `serious-condition`, `error`, `warning`, `simple-condition`, `simple-error`, `simple-warning`, `type-error`, `control-error`, `program-error`, `cell-error`, `unbound-variable` and `undefined-function`.
SIGNAL, ERROR, WARN, MAKE-CONDITION, HANDLER-BIND, HANDLER-CASE, IGNORE-ERRORS and TYPEP work for those types, and so do the slot readers `simple-condition-format-control`, `simple-condition-format-arguments`, `type-error-datum`, `type-error-expected-type` and `cell-error-name`.
The rest of chapter 9 is absent or narrower:

1. **No DEFINE-CONDITION.**
   A program cannot define a condition type, and the standard types have only the slots their readers name.
2. **Type specifiers are standard condition type names.**
   A HANDLER-BIND binding or HANDLER-CASE clause names one of the thirteen types.
   TYPEP answers for those names, `t` and `nil`, and diagnoses any other type specifier, including compound ones such as `(or error warning)`.
3. **No restarts and no debugger.**
   There is no RESTART-CASE, INVOKE-RESTART, CERROR, MUFFLE-WARNING, INVOKE-DEBUGGER, `*debugger-hook*` or `*break-on-signals*`.
   An error no handler takes leaves the program on the error channel with a diagnostic, where SBCL enters its debugger.
   Cleanups between the signal and the top run as that error leaves, as they did for every error before this step.
4. **WARN prints nothing.**
   A warning no handler takes makes WARN return `nil`, as the standard says, but no text is written, because `cl` has no streams.
5. **Format controls are stored, not interpreted.**
   A condition made from a string keeps the string and its arguments, which the readers return; nothing formats them.
6. **Some errors the machine finds are not signaled.**
   Running out of heap, frames, steps, call width or symbol storage, a malformed core tree, and a malformed macro expansion remain plain errors, which no handler can see.
   So do three errors that SBCL signals as `type-error`: an improper list given to APPLY, APPEND or VALUES-LIST, a non-designator given to SIGNAL, ERROR or WARN, and a bad initarg given to MAKE-CONDITION.
7. **A HANDLER-CASE has at most three typed clauses** under the conformance driver's default limit of eight children per core node, because each clause adds two statements to the TAGBODY the expansion builds.
8. **`%handler-bind` is an ordinary function name.**
   HANDLER-BIND expands to a call of it, so a program can call it too.

## Why

The step's brief asks for condition objects of a fixed standard type set and the operators that signal and handle them, and leaves DEFINE-CONDITION, other slots, restarts and the debugger to later work.
Restarts are the second step of the same lane.
Compound type specifiers and TYPEP on non-condition types need the type system that the numeric and sequence lanes bring.
The plain errors in item 6 either have no Lisp-visible object to report (a capacity) or would need the builtin that failed to say which argument it rejected for a reason other than its type.

## Consequences

- The corpus observes conditions only through TYPEP, the slot readers, and which handler ran, never through message text.
- A test may pin any item here; each is a deliberate limit.
- The restarts step must give WARN its MUFFLE-WARNING restart, and decide whether an unhandled error then offers the debugger's restarts.

## Revisit condition

Items 1 to 5 close as later lanes add DEFINE-CONDITION, restarts, the type system and streams.
Item 6 closes per error when a builtin reports why it failed in a form the machine can signal.
Item 7 closes if the driver's core width grows or HANDLER-CASE gains a narrower expansion.

## 2026-12-13 — restarts

The restarts step closes item 3's restarts and leaves its debugger.
RESTART-BIND, RESTART-CASE, WITH-SIMPLE-RESTART, FIND-RESTART, COMPUTE-RESTARTS, RESTART-NAME, INVOKE-RESTART, CERROR, and the standard restart functions ABORT, CONTINUE, MUFFLE-WARNING, STORE-VALUE and USE-VALUE are implemented, and WARN establishes MUFFLE-WARNING around its signal.
An error no handler takes still leaves on the error channel, with any restarts unused: there is no debugger to offer them.

These limits are new, and each may be pinned:

9. **A restart is not associated with a condition** (CLHS 9.1.4.2.4).
   Every restart is visible to every condition; the condition argument of FIND-RESTART, COMPUTE-RESTARTS and the restart functions is accepted and ignored, and RESTART-CASE does not associate its restarts with a condition its form signals.
   A RESTART-CASE clause's `:test` option is diagnosed rather than ignored, since ignoring it would show a restart the program meant to hide.
10. **No restart has a report or an interactive function.**
    RESTART-CASE skips `:report` and `:interactive`, WITH-SIMPLE-RESTART never evaluates its format control's arguments, and INVOKE-RESTART-INTERACTIVELY does not exist.
    SBCL evaluates those arguments only when a report is printed, so no program that does not print a report can tell.
11. **RESTART-BIND takes no options.**
    A binding is `(name function)`; `:report-function`, `:interactive-function` and `:test-function` are diagnosed.
12. **The errors the machine signals establish no restarts.**
    SBCL establishes USE-VALUE, STORE-VALUE and CONTINUE around an unbound variable, among others; in `cl`, only the restarts a program establishes, WARN's MUFFLE-WARNING and CERROR's CONTINUE exist.
    A program that runs with no restarts around it finds none, where SBCL's top level always has ABORT and CONTINUE, so ABORT with no restart of the program's own signals a `control-error` in `cl`.
13. **A RESTART-CASE has at most three clauses** under the conformance driver's default limit of eight children per core node, for the reason item 7 gives for HANDLER-CASE.
14. **`%restart-bind` is an ordinary function name,** as item 8 says of `%handler-bind`.

Item 3 now revisits with the debugger, and items 9 to 12 close as later lanes add condition association, reports with streams, and machine-established restarts.

## 2026-12-30: TYPEP answers more type names

The sequence-library step that adds MAP, COERCE and EQUALP (`step-brief-language.md`, branch `cl-map-and-coerce`) makes TYPEP answer LIST, CONS, NULL, SYMBOL, KEYWORD, BOOLEAN, CHARACTER, STRING, SIMPLE-STRING, VECTOR, SIMPLE-VECTOR, ARRAY, SIMPLE-ARRAY, SEQUENCE, FUNCTION, ATOM and RESTART, beside the number types the numeric steps added.

- **Item 2 narrows.**
  TYPEP still diagnoses a compound type specifier, and any name that is none of these, a number type, a condition type, `t` or `nil`.
  TYPE-OF is present, and answers only names TYPEP knows (DIV-0050).

## 2026-12-31: TYPEP of the stream types

The streams step that adds string output streams (`step-brief-language.md`, branch `cl-string-streams`) makes TYPEP answer STREAM and STRING-STREAM.

- **Item 2 narrows** by those two names; every other specifier is as the note of 2026-12-30 says.
