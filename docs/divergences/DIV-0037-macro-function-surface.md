# DIV-0037: macro functions are top-level definitions returning source data

- **Status:** open
- **Date:** 2026-12-05
- **Step:** C5c
- **Class:** `scope-decision`
- **Authority:** `docs/cl-language-plan.md`, C5c; CLHS DEFMACRO, 3.2.3.1 and 3.4.4

C5c implements DEFMACRO with program-wide definitions, destructuring macro lambda lists, `&body`, `&whole` and `&environment`.
Three parts of the standard surface are diagnosed rather than implemented.

1. **DEFMACRO is processed only as a top-level form.**
   The driver installs a definition while processing top-level forms in source order, including the subforms of top-level PROGN and the expansions of top-level macro calls.
   A DEFMACRO in any other executable position, such as inside LET, is diagnosed during expansion.
   SBCL defines the macro when such a form runs.
2. **A macro expansion must have source syntax.**
   The expansion is copied into datum storage before it is expanded again and elaborated.
   A function object has no datum representation, so returning one is diagnosed.
   SBCL treats such an object as a self-evaluating literal.
3. **Keyword parameters do not destructure.**
   `&key ((:k (a b)))` is diagnosed.
   Required, optional and rest positions destructure, including dotted patterns and nested `&whole`.

The expansion environment passed to a macro is `NIL`, the designator of the null lexical environment.
Without MACROLET or SYMBOL-MACROLET, every expansion happens in that environment.
This is an implementation-dependent representation that the standard permits, so it is not a divergence.
SBCL passes a non-NIL environment object, so a program that tests the environment's truth value can observe the difference.

Revisit item 1 when a step adds EVAL-WHEN or non-top-level definition semantics.
Revisit item 2 when the datum layer can hold literal objects that have no printed syntax.
Revisit item 3 if a program needs keyword destructuring.
