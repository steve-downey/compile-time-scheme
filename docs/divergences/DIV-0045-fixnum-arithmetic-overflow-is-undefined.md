# DIV-0045: fixnum arithmetic outside `int` is undefined

- **Status:** open
- **Date:** 2026-12-25
- **Step:** places and SETF, second step: the macros that read and write a place (`step-brief-language.md`)
- **Class:** `defect`
- **Authority diverged from:** ANSI Common Lisp, 12.1 and `+`

## What diverged

`cl`'s `+`, `-` and `*` take fixnums held in a C++ `int`, and compute in `int` with no check.
A result outside `int`'s range is signed overflow, which C++ leaves undefined.
At run time `(+ 2147483647 1)` gives `-2147483648` in an unsanitized build, and the undefined-behaviour sanitizer reports it.
In a constant evaluation the overflow is not a constant expression, so a compile-time test of it fails to compile.
ANSI makes the result an integer of any size: SBCL returns the bignum 2147483648.

The defect predates this step.
The step makes it easier to reach, since INCF and DECF add with `+` and `-`.

## Why

The numeric tower is its own lane in `docs/cl-language-plan.md`, and the brief for this step says not to widen it.
Until that lane runs, `cl` has no integer wider than a fixnum to overflow into.

## Consequences

A program whose arithmetic leaves `int` gets a wrong answer at run time and fails to compile at compile time.
No test may pin this: it is a defect.

## Revisit condition

Closed when `+`, `-` and `*` either produce an integer of the right value or signal an error for a result they cannot hold.
The second is a small change to `apply_numeric` in `eval/builtin.hpp`, and fits before the numeric tower if a step needs it.

## 2026-12-26: closed

The first step of the numeric tower (`step-brief-language.md`, branch `cl-numeric-policy`) closes this record.
`+`, `-` and `*`, and every integer function that step adds, compute in a 64-bit integer and check the result against the fixnum range before narrowing it, so no arithmetic overflows `int`, in a constant evaluation or at run time.
A result outside the range signals an `arithmetic-error`, which a program can handle; it is not a compile failure and not a wrapped value.
That the result is an error rather than SBCL's bignum is a scope decision, recorded in DIV-0046, which a test may pin.
