# DIV-0052: no iteration macros and no local functions

- **Status:** open
- **Date:** 2026-12-31
- **Step:** streams: string output streams (`step-brief-language.md`, branch `cl-string-streams`), where it was found
- **Class:** `defect`
- **Authority diverged from:** ANSI Common Lisp, sections 5.3 (FLET, LABELS, MACROLET) and 6.2 (DO, DO*, DOTIMES, DOLIST, LOOP)

## What diverged

1. **DOTIMES, DOLIST, DO, DO* and LOOP are not defined.**
   Each is read as a call to an undefined function, so a program that iterates with one fails with "undefined function", or with "the head of a form must name a function" when its first argument is a list.
   `cl` has BLOCK, RETURN-FROM, RETURN, TAGBODY and GO, which these macros are built from in CLHS, but not the macros themselves.
2. **FLET, LABELS and MACROLET are not defined.**
   A program cannot name a local function, so it must use DEFUN, which is global, or a LAMBDA called with FUNCALL.

## Why

No step had scheduled them.
The string-streams step found the gap when four of its corpus cases needed DOTIMES, DOLIST or FLET and had to be rewritten with MAPC and DEFUN to run at all.

## Consequences

Corpus cases must avoid these forms until they exist, and a case that uses them must be run through the driver before SBCL's agreement is trusted, since SBCL has them.
This is a `defect`: a test must never pin it (D16).

## Revisit condition

Closed when the forms are defined with CLHS semantics; the iteration step briefed in `step-brief-language.md` is meant to do that.

## Note (2027-01-01, step iteration)

Appended, not edited in place.

Items 1 and 2 are closed for DOTIMES, DOLIST, DO, DO*, the simple LOOP, FLET and LABELS, with these differences, which remain open:

1. **The extended LOOP is not implemented.**
   A LOOP whose forms include an atom, such as `(loop for i below 3 collect i)`, is diagnosed when it is expanded.
   This part is a `scope-decision`.
2. **MACROLET and SYMBOL-MACROLET are not implemented.**
   This part is a `scope-decision`.
3. **A local function does not shadow a user macro of the same name.**
   User macros are expanded before FLET and LABELS are lowered, so in `(flet ((m () 1)) (m))`, where `m` is also a DEFMACRO, the call expands as the macro.
   CLHS says the local function shadows the macro; this part is a `defect`.
4. **A local function may have the name of a standard function.**
   `(flet ((car (x) x)) (car 1))` calls the local function, as CLHS 11.1.2.1.2 leaves undefined; SBCL signals a package-lock error instead.
   This part is a `scope-decision`.

DOLIST binds its variable afresh on each pass and DOTIMES binds its variable once and steps it, as SBCL does; CLHS leaves both open.
