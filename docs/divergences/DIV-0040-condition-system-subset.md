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
