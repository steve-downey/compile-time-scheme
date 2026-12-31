# DIV-0048: floats have no complex results, no printer and few float functions

- **Status:** open
- **Date:** 2026-12-28
- **Step:** numeric tower, floats (`step-brief-language.md`, branch `cl-floats`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, 12.1.4, 12.1.5 and EXPT

## What diverged

1. **A power that would be complex is a plain error.**
   EXPT of a negative base and a power that is not an integer, such as `(expt -8.0 1/3)`, fails with "complex numbers are not implemented".
   ANSI gives a complex number, and SBCL returns `#C(1.0 1.7320508)`; `cl` has no complex numbers, and no condition a program can handle is signaled.
   A negative base and a float power whose value is an integer, such as `(expt -8.0 2.0)`, is real and is answered.
2. **A float cannot be printed.**
   `cl` has no printer of values, so no float is ever written in the form PRIN1 gives.
   A float that a macro returns goes back to source as the shortest spelling that reads back as it, in scientific form with the marker `E` for a single-float and `D` for a double: `(/ 3 2.0)` returns 1.5, and the datum printer writes `1.5E0`, where SBCL prints `1.5`.
3. **Most float functions are absent.**
   FFLOOR, FCEILING, FTRUNCATE and FROUND; SQRT, EXP, LOG and the trigonometric functions; DECODE-FLOAT, INTEGER-DECODE-FLOAT, SCALE-FLOAT, FLOAT-SIGN, FLOAT-DIGITS, FLOAT-PRECISION and FLOAT-RADIX; COERCE; the constants such as MOST-POSITIVE-DOUBLE-FLOAT and SINGLE-FLOAT-EPSILON; and `*read-default-float-format*`, which is always SINGLE-FLOAT.
4. **A float literal too large for its format fails when it is evaluated.**
   The failure is the plain error "float literal is too large", which no handler sees, as SBCL's reader error is outside the program's handlers.
   SBCL fails while it reads the form, before any of it runs, where `cl` runs whatever is evaluated before the literal.
5. **EXPT of a power that is not an integer may differ from SBCL in the last place.**
   EXPT computes such a power with C++'s `pow` in double, as SBCL calls the C library's, and rounds it once to the result's format.
   A constant evaluation folds `pow` correctly rounded, and a run-time call uses the C library's `pow`, whose error is within about half a unit in the last place but which is not always correctly rounded, so the two can differ in the last bit.
   Near the ends of a double's range the power is computed in long double and rounded again, which can differ from SBCL's in the last bit too.

One difference from SBCL is not a divergence from ANSI.
A literal below the least positive float reads as the nearest float, so `1.4e-45` is the least positive single-float, where SBCL 2.6.0 reads every such literal as zero.
The corpus has no such literal, since it agrees with SBCL.

## Why

The numeric tower lane in `docs/cl-language-plan.md` ends with floats, and complex numbers are not in it.
A printer of values is its own work, which printing an integer in another radix waits for too (DIV-0046).
The float functions not listed in the step's brief are each small, and none is needed for floats to be values that compute and compare.
Folding `pow` in a constant evaluation needs no library, and the run-time library is what SBCL uses, so this is the closest `cl` can be to both without writing its own correctly rounded `pow`.

## Consequences

A test may pin items 1 to 4.
No test pins item 5: the corpus checks only powers whose results the two `pow`s agree on, and a case that showed a difference would be a defect of the run-time library, not of `cl`.

## Revisit condition

Item 1 closes if `cl` gains complex numbers; item 2 with a printer of values; item 3 as a step adds each function; item 4 if the reader gains number semantics; item 5 if `cl` computes powers itself, correctly rounded.

## 2026-12-29: item 2 closed

The printer-of-values step (`step-brief-language.md`, branch `cl-value-printer`) writes a float as SBCL does: PRIN1-TO-STRING of 1.5 is `1.5`, of 1.5d0 is `1.5d0`, and of 1e10 is `1.0e10`.
A float that a macro returns still goes back to source in the reader's spelling, `1.5E0`, which reads back as the same float.

## 2026-12-29: item 3 narrows, and items 1 and 5 widen

The float-functions step (`step-brief-language.md`, branch `cl-float-functions`) adds FFLOOR, FCEILING, FTRUNCATE and FROUND; SQRT, EXP, LOG, SIN, COS, TAN, ASIN, ACOS, ATAN, SINH, COSH and TANH; DECODE-FLOAT, INTEGER-DECODE-FLOAT, SCALE-FLOAT, FLOAT-SIGN, FLOAT-DIGITS, FLOAT-PRECISION and FLOAT-RADIX; the float constants and PI; and COERCE to the number types.

Item 3 narrows to what is still absent: `*read-default-float-format*`, which is always SINGLE-FLOAT; ASINH, ACOSH, ATANH, CIS, PHASE, CONJUGATE, REALPART, IMAGPART and the other functions of complex numbers; and COERCE to any type specifier that is not a number type or T, which is a plain error even when the object already has the type, until the sequence library coerces between sequences.
The new constants, like MOST-POSITIVE-FIXNUM, can be bound and assigned (DIV-0047).

Item 1 widens: SQRT and LOG of a negative number, LOG with a negative base, and ASIN and ACOS outside minus one to one are the same plain error, "complex numbers are not implemented", where SBCL returns a complex number.

Item 5 widens to every function the step computes with the C library's double functions, as SBCL does: a constant evaluation folds each one correctly rounded, and a run-time call may differ from it, and from SBCL, in the last place of a double-float result.
SQRT is correctly rounded in both.
EXP, SINH and COSH of an argument past 708 in magnitude are computed in long double and rounded once, and there `cl` can be closer than SBCL: SINH of 710.4d0 is `1.6663642832806496d308` in `cl`, the correctly rounded value, and `1.6663642832806494d308` in SBCL.
The corpus checks a double-float result exactly only where a constant evaluation, a run and SBCL agree, and that one within a tolerance.

## 2026-12-30: COERCE to the sequence types

The sequence-library step that adds MAP, COERCE and EQUALP (`step-brief-language.md`, branch `cl-map-and-coerce`) makes COERCE answer LIST, VECTOR, SIMPLE-VECTOR, STRING, SIMPLE-STRING, SEQUENCE and CHARACTER.

- **Item 3 narrows.**
  An object already of the type is returned itself, and so is an object already of CONS, NULL, SYMBOL, FUNCTION or any other type TYPEP answers by kind.
  COERCE to such a type that the object is not of, or to a condition type or a compound specifier, is still a plain error.
