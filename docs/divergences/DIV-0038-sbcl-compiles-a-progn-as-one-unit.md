# DIV-0038: SBCL compiles a top-level `progn` as one unit

- **Status:** external oracle discrepancy; interpreter check in use
- **Date:** 2026-12-05
- **Step:** none; found by the keyword and aux corpus on the language branches, fixed on `main`
- **Authority diverged from:** ANSI Common Lisp 3.1.2.1.2.3, Function Forms, and 3.4.1, Ordinary Lambda Lists
- **Classification:** toolchain

## Witness

```lisp
(progn
  (defun mark () 0)
  ((lambda (&key x &aux (y (mark))) (+ (* 10 x) y))
   :x (progn (defun mark () 1) 3)
   :x (progn (defun mark () 2) 4)))
```

The arguments are evaluated left to right, so `mark` has its third definition when the `&aux` initializer calls it.
The first `:x` wins, and the result is `32`.
SBCL 2.6.0.debian's default evaluator compiles the whole `progn` and returns `30`: the call to `mark` uses the definition the same unit gave it.
SBCL 2.2.9.debian returned `32` for the same form.
Declaring `mark` `notinline` restores `32` under the compiler, and so does binding `sb-ext:*evaluator-mode*` to `:interpret` around `eval`.

## What diverged

The SBCL differential evaluates each corpus entry under SBCL's interpreter, not its compiler.
`cl` processes one form at a time and never assumes a global function keeps its definition, so the interpreter is the closer oracle.
A compiler may make that assumption within one file, under CLHS 3.2.2.3, and SBCL applies it to one `eval` of a `progn`.

## Consequences

`conformance/sbcl_differential.test.cpp` wraps every form in `(let ((sb-ext:*evaluator-mode* :interpret)) (eval '(progn ...)))`.
The checked comparison covers scalar results only, so error cases the compiler diagnoses and the interpreter accepts do not reach it.
A per-case interpreter selection added for DIV-0035 is redundant once this lands under it.

## Revisit condition

Recheck when changing the SBCL oracle version.
Return to compiled evaluation if a case needs compiler-only behaviour; a case that redefines a function during a call then needs a `notinline` declaration in its SBCL form.
