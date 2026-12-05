# DIV-0024: lambda-list keywords (`&optional`, `&rest`, ...) are diagnosed, not bound

- **Status:** open
- **Date:** 2026-08-11
- **Step:** R6 (conformance corpus and differential oracle); discovered and
  flagged by R5 (`src/smd/cl/eval`)
- **Authority diverged from:** ANSI Common Lisp

## What diverged

ANSI lambda lists support `&optional`, `&rest`, `&key`, `&aux` and more
(ANSI 3.4.1). `elaborator::read_lambda_list`
(`src/smd/cl/elaborator/elaborate.hpp`) accepts only required parameters:
any parameter name starting with `&` is diagnosed as "lambda list keywords
are not yet supported" rather than silently bound as an ordinary parameter
named e.g. `&optional`.

## Why

Decision D19, and the elaborator's own comment beside `read_lambda_list`:
binding `&optional` as an ordinary parameter name would be the kind of
silent misreading D19 rules out — a caller writing `(defun f (x &optional
y) ...)` and getting a two-required-parameter function with a parameter
literally named `&optional` is worse than a diagnosed error. This is a
deliberate, decision-backed scope limit, not an oversight: required
parameters only is what R4/R5 built, and the diagnostic exists specifically
so the gap fails loud rather than silent.

## Consequences

- No corpus entry may use `&optional`, `&rest`, `&key`, or `&aux` in a
  lambda list and expect binding; `src/smd/cl/conformance/corpus.hpp`
  contains none.
- `data-and-control-flow/defun.lsp`'s `defun.5`/`defun.6`/`defun.7`
  (`ansi-test`, `&aux`/`&optional`/`&key` respectively) were not adaptable
  for this reason, among others (they also use `declare (special ...)`,
  itself out of scope).

## Revisit condition

Closed when a step extends `read_lambda_list` to recognize and bind at
least one lambda-list keyword, which is its own scoped piece of work
(binding semantics, not just recognition — `&optional`'s default-value
forms are themselves expressions needing evaluation in the right
environment).

## 2026-12-01 — C2a disposition

Ordinary functions now bind `&optional` parameters, initialization forms, supplied-p variables and a trailing `&rest` parameter through the same binder for named and anonymous calls.
Defaults execute in the partially bound callee environment through machine continuations.
The original required-only restriction is removed for this prefix.
`&key`, `&allow-other-keys`, `&aux` and the parameter/argument capacity review remain for C2b; macro lambda lists remain for C5c.
The record remains open for those remaining forms.

## 2026-12-01 — C2b disposition: ordinary lambda lists implemented

Ordinary lambda lists now support `&key`, explicit external keyword names, supplied-p variables, `&allow-other-keys` and sequential `&aux`, in addition to C2a's optional/rest prefix.
One binder handles named functions, lambdas, `funcall` and `apply`.
Keyword validation covers repeated arguments, unknown names, odd tails and the leftmost call-site `:allow-other-keys` value.
Aux variables may shadow earlier variables.
The parameter and default call-argument capacities are now 64; tests configure reader/core storage explicitly to exercise 50-parameter forms.
DIV-0024 is closed for ordinary lambda lists.
Macro lambda lists, destructuring, `&whole` and `&environment` remain outside this claim and belong to C5c.

## 2026-12-05 — C5c disposition: macro lambda lists

DEFMACRO now accepts macro lambda lists.
A pattern is split into ordinary lambda lists at each nested pattern, and those lists are bound through the C2b binder.
Defaults, supplied-p variables, keyword parsing, `&aux` and arity diagnostics therefore follow the same rules for macros as for functions.
`&body` and dotted tails spell `&rest`; `&whole` and `&environment` are supported in their specified positions.
Destructuring a keyword parameter is diagnosed under DIV-0037.
The record is closed for `cl`.
