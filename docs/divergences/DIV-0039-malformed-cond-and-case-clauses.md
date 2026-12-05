# DIV-0039: malformed COND and CASE clauses are diagnosed

- **Status:** open
- **Date:** 2026-12-05
- **Step:** C5d
- **Class:** `scope-decision`
- **Authority:** `docs/cl-language-plan.md`, C5d; CLHS COND and CASE

The standard gives COND and CASE clause syntax but does not say what happens when a form breaks it.
`cl` diagnoses three such forms at expansion.

1. **A COND clause that is not a nonempty list.**
   `(cond 1)` and `(cond ())` are diagnosed.
   SBCL 2.6.0 also signals an error for both.
2. **A CASE clause that is not a nonempty list.**
   `(case 1 1)` is diagnosed.
   SBCL warns and ignores the clause, returning `NIL`.
3. **T or OTHERWISE as the designator of a clause that is not last.**
   `(case 1 (otherwise 2) (1 3))` and `(case 1 (t 2) (1 3))` are diagnosed.
   CLHS CASE says these symbols may not be used as key designators, and names `(t)` and `(otherwise)` as the way to use them as keys.
   SBCL warns and treats the clause as matching, returning `2`.

These cases are in the corpus as expected errors.
The SBCL differential compares only scalar results, so SBCL's warnings and values for items 2 and 3 are not compared automatically.

Revisit if a program needs SBCL's permissive reading of either form.
