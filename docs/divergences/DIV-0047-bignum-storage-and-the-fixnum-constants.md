# DIV-0047: bignums live in a fixed pool, and the fixnum constants are not constant variables

- **Status:** open
- **Date:** 2026-12-27
- **Step:** numeric tower, bignums (`step-brief-language.md`, branch `cl-bignums`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, 12.1.4 and MOST-POSITIVE-FIXNUM

## What diverged

1. **A bignum's digits live in a pool of fixed size, and are never reclaimed.**
   The pool holds `limits::digits` base-2^32 digits, 128 by default, across every bignum a program makes.
   Bignums are interned, so a value is stored once however often it is computed, but each distinct value stays.
   A program that makes more distinct bignums than the pool holds fails with the plain error "bignum storage is full", as one that makes too many cons cells does; it is not a condition a program can handle.
   ANSI integers are bounded only by memory.
2. **MOST-POSITIVE-FIXNUM and MOST-NEGATIVE-FIXNUM are not constant variables.**
   Reading one gives the right value, 2147483647 or -2147483648, but the machine supplies it only when the symbol has no binding and no global value.
   So `(setq most-positive-fixnum 0)` is not an error, and a LET may bind either name, lexically.
   ANSI makes them constant variables, which a conforming program must not assign or bind.
3. **An integer literal is at most 64 characters.**
   The reader keeps a token in 64 characters, so a longer literal does not read; a larger integer can still be computed.

Two differences from SBCL are not divergences from ANSI.
The fixnum range is that of a C++ `int`, where SBCL's is 62 bits; ANSI requires only that it include -32768 to 32767.
EQ of two bignums with the same value is true, because they have one handle; SBCL's is usually false, and ANSI leaves EQ of numbers to the implementation.

## Why

A heap whose pools have fixed capacities is how `cl` runs in a constant evaluation (decision D14), and no pool is reclaimed, the string pool included.
Interning is what lets EQL, EQUAL and every function that compares with EQL compare two bignums by their handles, as they compare every other value, so none of them needed to change.
Constants need a way to stop assignment and binding that `cl` does not have yet.
The two are not installed at startup as special variables with values, which is what a global variable is in `cl`: that made every compile-time test of the machine need about two and a half times the memory, 9.5 GB in a Debug build against 3.8 GB.

## Consequences

A test may pin each item.
A program that computes many large distinct integers needs a larger `limits::digits`.

## Revisit condition

Item 1 closes if the heap gains reclamation; item 2 when `cl` has constants, with DEFCONSTANT; item 3 if the reader's token capacity grows.

## 2026-12-28: ratios are interned in a fixed list too

The ratio step (`step-brief-language.md`, branch `cl-ratios`) stores each ratio in a heap cons cell, and the heap keeps a list of those cells so that every ratio with one value has one cell.
The list holds `limits::ratios` cells, 32 by default, and is never reclaimed, so item 1 covers ratios as it covers bignums.
A program that makes more distinct ratios than the list holds fails with the plain error "ratio storage is full".
Item 3 covers ratio literals too: a ratio's spelling is at most 64 characters.
