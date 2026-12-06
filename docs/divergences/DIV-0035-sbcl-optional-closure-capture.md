# DIV-0035: SBCL 2.2.9 copies a captured parameter in an optional initializer

- **Status:** external oracle discrepancy; interpreter check in use
- **Date:** 2026-12-01
- **Step:** C3 (lexical bindings)
- **Authority diverged from:** ANSI Common Lisp 3.1.4, Closures and Lexical Binding
- **Classification:** toolchain

## Witness

```lisp
(funcall ((lambda (x &optional (f (lambda () x)))
            (setq x 9)
            f)
          1))
```

The result is `9`: the default's closure and the function body refer to the same binding of `x`.
SBCL 2.2.9.debian's default compiled evaluation returns `1`.
With `sb-ext:*evaluator-mode*` bound to `:interpret` around `eval`, the same SBCL returns `9`.
An ordinary closure created in the body also observes the write under compiled evaluation.
The discrepancy is specific to the oracle; `cl` retains shared binding locations and expects `9`.

## Corpus check

`closure.optional-capture` retains its ANSI-derived expectation and uses SBCL's interpreter for the checked-in scalar corpus check.
The other C3 cases use the default compiled evaluator.
The separately run error-outcome checks use the compiler; the interpreter accepts duplicate `let` bindings that the compiler diagnoses.

## Revisit

Recheck this witness when changing the pinned SBCL oracle version.
Remove the interpreter selection if compiled evaluation agrees with the specification; retain the corpus witness.
