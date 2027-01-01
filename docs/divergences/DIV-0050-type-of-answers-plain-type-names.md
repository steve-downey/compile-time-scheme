# DIV-0050: TYPE-OF answers plain type names

- **Status:** open
- **Date:** 2026-12-30
- **Step:** sequence library: MAP, COERCE and EQUALP (`step-brief-language.md`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, TYPE-OF, and SBCL 2.6.0 as the corpus oracle

## What diverged

TYPE-OF returns a symbol naming the kind of its argument, where SBCL often returns something more precise.

1. **Integers are FIXNUM or BIGNUM.**
   SBCL returns a range, such as `(INTEGER 0 4611686018427387903)` for a small natural number, `(INTEGER -4611686018427387904 -1)` for a small negative one, and `(INTEGER 4611686018427387904)` for a large one.
2. **Strings are SIMPLE-STRING and vectors are SIMPLE-VECTOR.**
   SBCL returns `(SIMPLE-ARRAY CHARACTER (2))` for a string of two characters and `(SIMPLE-VECTOR 1)` for a vector of one element.
3. **Characters are CHARACTER.**
   SBCL returns STANDARD-CHAR for a standard character and BASE-CHAR or CHARACTER for others.
4. **Functions are FUNCTION.**
   SBCL returns COMPILED-FUNCTION, or, in its interpreter, an implementation type of its own.
5. **TYPEP does not answer SBCL's names.**
   TYPEP answers none of the compound specifiers above, nor STANDARD-CHAR, BASE-CHAR or COMPILED-FUNCTION; they are diagnosed, as every type specifier TYPEP does not know is (DIV-0040, item 2).

Every other answer is SBCL's: RATIO, SINGLE-FLOAT, DOUBLE-FLOAT, CONS, NULL, BOOLEAN, KEYWORD, SYMBOL, RESTART, and a condition's own type.

## Why

CLHS requires that an object be of the type TYPE-OF returns, and that the type be a recognizable subtype of any built-in type of a fixed list the object is of.
Each of `cl`'s answers is a supertype of SBCL's, so each is of the kind CLHS asks for, though less precise.
A compound specifier needs a type system that can answer one, which `cl` does not have, and an answer TYPEP could not read back would break `(typep x (type-of x))`.
That property holds in `cl` for every object, because every name TYPE-OF returns is one TYPEP answers.

## Consequences

The corpus compares TYPE-OF with SBCL by EQ only for the kinds where both return the same name, and otherwise by TYPEP of the answer, which holds in both implementations.
A program that prints the result of TYPE-OF, or compares it with EQUAL to a compound specifier, sees the difference.

## Revisit condition

A type system that answers compound type specifiers, integer ranges and array types; then TYPE-OF can return what SBCL returns.

## 2026-12-31: streams

The streams step (`step-brief-language.md`, branch `cl-string-streams`) adds string output streams, and TYPE-OF of one is STRING-STREAM, where SBCL returns `SB-IMPL::STRING-OUTPUT-STREAM`.
STRING-STREAM is a name TYPEP answers, so `(typep x (type-of x))` still holds of every object; DIV-0051 item 9 records the same difference.
