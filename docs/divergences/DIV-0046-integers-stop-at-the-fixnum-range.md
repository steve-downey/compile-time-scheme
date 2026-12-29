# DIV-0046: integers stop at the fixnum range, and `/` gives no ratios

- **Status:** open
- **Date:** 2026-12-26
- **Step:** numeric tower, first step: integer arithmetic and the shared numeric policy (`step-brief-language.md`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, 12.1

## What diverged

1. **Integers are fixnums, and a fixnum is a C++ `int`.**
   The range is -2147483648 to 2147483647.
   A result outside it signals an `arithmetic-error`, whose operation is the function and whose operands are its arguments.
   ANSI makes the result an integer of any size: SBCL returns a bignum.
   Each partial result of `+`, `-` and `*` is checked, so `(+ 2147483647 1 -1)` signals too, where SBCL returns 2147483647.
2. **`/` of integers gives an integer or signals.**
   When the quotient is not an integer, `/` signals an `arithmetic-error`; ANSI makes it a ratio.
   `(/ 2)` is a ratio too, so only `(/ 1)` and `(/ -1)` succeed with one argument.
   A zero divisor signals `division-by-zero` before any ratio is found, wherever it falls among the arguments.
3. **MOST-POSITIVE-FIXNUM and MOST-NEGATIVE-FIXNUM are not defined.**
   Their values would be 2147483647 and -2147483648.
4. **Integer syntax outside the fixnum range is read but not evaluated.**
   The reader keeps it as a bignum datum, and evaluating one is an error, as it was before this step.
5. **TYPEP knows NUMBER, REAL, RATIONAL, INTEGER and FIXNUM, and no other numeric type.**
   Each holds of exactly the fixnums, since a fixnum is the only number there is.
   BIT, UNSIGNED-BYTE, compound specifiers such as `(integer 0 9)`, and the type names of floats and ratios are not answered.
6. **Absent integer functions.**
   GCD, LCM, ISQRT, EXPT, SIGNUM, the bit and byte functions such as LOGAND and ASH, and the radix printer are not implemented.

ANSI says `/` should signal `division-by-zero` for a zero divisor, and `cl` does so for `(/ 0 0)`.
SBCL 2.6.0's interpreter returns 0 there, so that case is pinned by a unit test rather than checked against SBCL.

## Why

The numeric tower lane in `docs/cl-language-plan.md` gives bignums, ratios and floats a step each, after the shared policy that this step writes in `docs/compiler_architecture.org`, section "The numeric policy and integer arithmetic".
Until the bignum step, there is no integer wider than a fixnum to produce, and until the ratio step, no ratio.
An error the program can handle is the closest answer that is not wrong.

## Consequences

A test may pin each item.
The bignum step changes item 1 from an error to the right integer, and items 3 and 4 with it; the ratio step changes item 2.
Neither changes an answer that `cl` gives today without an error, which is what the policy requires of them.

## Revisit condition

Items 1, 3 and 4 close with the bignum step, item 2 with the ratio step, item 5 as each numeric type arrives and with compound type specifiers, and item 6 when a step adds those functions.

## 2026-12-27: items 1, 3 and 4 closed

The bignum step of the numeric tower (`step-brief-language.md`, branch `cl-bignums`) adds integers of any size.
Item 1 closes: a result outside the fixnum range is a bignum, and every integer function gives the integer ANSI gives, for arguments and results of any size.
`(+ 2147483647 1 -1)` is 2147483647, as in SBCL, since no partial result is checked any more.
Item 3 closes: MOST-POSITIVE-FIXNUM is 2147483647 and MOST-NEGATIVE-FIXNUM is -2147483648; that they are not constant variables is recorded in DIV-0047.
Item 4 closes: integer syntax outside the fixnum range evaluates to its bignum, in code, in quoted data and in a macro's arguments and expansion.
Item 5 narrows: TYPEP also knows BIGNUM, and FIXNUM now holds of the fixnums only.
Items 2 and 6 stand: `/` still gives no ratios, and the integer functions it lists are still absent.

## 2026-12-28: item 2 closed

The ratio step of the numeric tower (`step-brief-language.md`, branch `cl-ratios`) adds ratios.
Item 2 closes: `/` of integers whose quotient is not an integer gives the ratio in lowest terms, `(/ 2)` is 1/2, and `/` takes ratios too.
A zero divisor still signals `division-by-zero`, wherever it falls among the arguments.
Item 5 narrows: TYPEP also knows RATIO, and NUMBER, REAL and RATIONAL hold of ratios as well as integers.
Item 6 stands: the integer functions it lists are still absent.

## 2026-12-28: item 6 narrowed

The integer-function step of the numeric tower (`step-brief-language.md`, branch `cl-integer-functions`) adds GCD, LCM, ISQRT, EXPT of a rational base and an integer power, SIGNUM, LOGAND, LOGIOR, LOGXOR, LOGEQV, LOGNOT, ASH, INTEGER-LENGTH, LOGCOUNT and LOGBITP, for integers of any size.
Item 6 narrows to what is still absent: BOOLE and its constants, LOGNAND, LOGNOR, LOGANDC1, LOGANDC2, LOGORC1, LOGORC2 and LOGTEST; the byte functions BYTE, LDB, DPB, MASK-FIELD, DEPOSIT-FIELD and LDB-TEST; and the radix printer.
`cl` has no printer of values, only the printer of datums the SBCL differential uses, so printing an integer in another radix waits for one.
EXPT of a rational power signals a `type-error` whose expected type is INTEGER, where ANSI gives a float; that closes with the float step.
Item 5 narrows: TYPEP also knows BIT, UNSIGNED-BYTE and SIGNED-BYTE, but not their compound forms with a size.

## 2026-12-28: items 5 and 6 narrowed by floats

The float step of the numeric tower (`step-brief-language.md`, branch `cl-floats`) adds SINGLE-FLOAT and DOUBLE-FLOAT.
Item 6 narrows: EXPT of a rational power gives a float, as ANSI says, and no longer signals a `type-error`; a power that would be complex is recorded in DIV-0048.
Item 5 narrows: TYPEP also knows FLOAT, SINGLE-FLOAT, DOUBLE-FLOAT, SHORT-FLOAT and LONG-FLOAT, and NUMBER and REAL hold of floats; compound type specifiers are still not answered.
The radix printer still waits for a printer of values, which printing a float waits for too (DIV-0048).

## 2026-12-29: the radix printer added

The printer-of-values step (`step-brief-language.md`, branch `cl-value-printer`) writes integers and ratios in any base from 2 to 36, with `*print-base*`, `*print-radix*` and WRITE-TO-STRING's `:base` and `:radix`, and FORMAT's `~B`, `~O`, `~X` and `~nR`.
Item 6 narrows to BOOLE and its constants, the other LOG functions and the byte functions.
