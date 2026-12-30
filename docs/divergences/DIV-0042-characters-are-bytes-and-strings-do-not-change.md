# DIV-0042: characters are bytes with ASCII meaning, and strings do not change

- **Status:** open
- **Date:** 2026-12-24
- **Step:** strings and characters, first step: executable characters and strings (`step-brief-language.md`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, chapters 13 and 16

## What diverged

`cl` has CHARACTERP, STRINGP and STRING; CHAR-CODE, CODE-CHAR, CHAR-UPCASE, CHAR-DOWNCASE, UPPER-CASE-P, LOWER-CASE-P, ALPHA-CHAR-P, ALPHANUMERICP and DIGIT-CHAR-P; CHAR= through CHAR>= and CHAR-EQUAL through CHAR-NOT-LESSP; CHAR and SCHAR; LENGTH and COPY-SEQ of a string; STRING= through STRING>= and STRING-EQUAL through STRING-NOT-LESSP; MAKE-STRING; and STRING-UPCASE, STRING-DOWNCASE and STRING-CAPITALIZE.
Within those, and around them:

1. **A character is a byte, and only ASCII has meaning.**
   A character's code is its byte read unsigned, from 0 to 255, so CODE-CHAR of 256 or more returns `nil`.
   The letters are the 52 ASCII letters, the digits are 0 to 9, and case maps one ASCII letter to the other.
   A code from 128 to 255 is a byte of whatever the source text held: it is no letter and no digit and has no case.
   SBCL's characters are Unicode code points, CHAR-CODE-LIMIT is 1114112 there, and `(alpha-char-p (code-char 233))` is true.
   The symbol CHAR-CODE-LIMIT is not defined.
2. **A string's characters never change.**
   `cl` has no SETF, so `(setf (char s i) c)` cannot be written, and NSTRING-UPCASE, FILL, REPLACE and the other functions that would change a string are absent.
   The heap's string pool could change a character in place; nothing asks it to yet.
3. **Each evaluation of a string literal makes a fresh string.**
   ANSI makes a literal one object, so a function returning `"a"` returns the same string each time it is called, as it does in SBCL.
   In `cl` the two are not EQ, and each evaluation takes room in the string pool, so a loop that evaluates a literal can run out of string storage.
4. **STRING of a symbol or a character makes a fresh string each call.**
   SBCL returns the symbol's own name, the same object each time.
5. **Strings are simple, and the only arrays.**
   There are no fill pointers, no adjustable strings, no other element types and no vectors; SCHAR is CHAR.
   MAKE-STRING accepts `:element-type` and ignores it.
   A string is still not a sequence to FIND, POSITION, REMOVE and the rest (DIV-0041, item 1).
6. **Bad indices and bounds are a `type-error` naming `INTEGER`.**
   CHAR given an index past the end, or a STRING= or case conversion given bounds that do not fit, signals a `type-error` whose datum is the index, as DIV-0041 item 5 records for the list functions.
   SBCL signals a more specific subtype of `type-error`.
7. **Many character and string functions are absent.**
   Among them: CHAR-NAME, NAME-CHAR, DIGIT-CHAR, GRAPHIC-CHAR-P, BOTH-CASE-P, STANDARD-CHAR-P, CHAR-INT, STRING-TRIM and its relatives, and the N- forms of the case conversions.
   A call to one is a call to an undefined function.

## Why

The reader has always read source text as bytes, and a byte per character keeps `value_character` the size it is.
ASCII is the repertoire on which every implementation agrees, so the conformance cases can be checked against SBCL without caveat.
Without SETF there is no way to write a change to a string, and the functions that change one in place belong with the sequence functions that will take strings.
A literal is made fresh because the machine makes a string when it evaluates the literal's node; making it once would need a place to keep it between evaluations.

## Consequences

A program that uses non-ASCII text sees its bytes, one character each, and no case for them.
A program that compares a literal with itself by EQ across evaluations gets a different answer from SBCL.
A test may pin any of these items.

## Revisit condition

Item 1 closes if a program needs Unicode, which would widen `value_character`.
Items 2, 5 and 7 narrow as SETF and the sequence functions on strings land.
Item 3 closes when literals are made once, when the program is elaborated.

## 2026-12-24: strings are sequences

The second step of the strings and characters lane (`step-brief-language.md`, branch `cl-string-sequences`) makes a string a sequence to the sequence functions; DIV-0041's note of the same date lists them.
It also adds STRING-TRIM, STRING-LEFT-TRIM and STRING-RIGHT-TRIM, whose character bag may be a list or a string.

- **Item 5's last sentence no longer holds.**
  FIND, POSITION, REMOVE and the rest take a string; SORT and STABLE-SORT still do not.
  Strings are still simple, and there are still no vectors.
- **Item 7 narrows.**
  STRING-TRIM and its relatives are present, and always return a fresh string, which ANSI allows.
  A list bag's elements that are not characters match nothing.
- **Item 2 stays open.**
  This step needs no way to change a string: NREVERSE and DELETE of a string make a fresh one, as DIV-0041's note records.

## 2026-12-25: vectors exist

The first step of the vectors lane (`step-brief-language.md`, branch `cl-vectors`) adds simple vectors, which DIV-0043 records.
Item 5's "no vectors" no longer holds: a string is now a vector, so VECTORP is true of it and AREF reads it, while SIMPLE-VECTOR-P is false of it and SVREF rejects it, as in SBCL.
Strings are still simple, and there are still no other element types.

## 2026-12-25: SETF stores into a string

The first step of the places lane (`step-brief-language.md`, branch `cl-setf`) adds SETF of CHAR, SCHAR, AREF and ELT, which DIV-0044 records.
A store replaces one character in the string's own run of the pool, so it changes that string and no other, and the string keeps its length and its identity.

- **Item 2 narrows.**
  A string's characters can now change, through SETF.
  The destructive string functions, such as NSTRING-UPCASE, FILL and REPLACE, are still absent, and NREVERSE and DELETE of a string still make a fresh one.
- **Item 3 now matters to a store.**
  Storing into a string literal changes only the string that evaluation made, as DIV-0044 item 5 says.

## 2026-12-26: the functions that change a string in place

The third step of the sequence library (`step-brief-language.md`, branch `cl-destructive-sequences`) adds FILL, REPLACE, NSTRING-UPCASE, NSTRING-DOWNCASE and NSTRING-CAPITALIZE, and makes SORT, STABLE-SORT and NREVERSE take a string and change it in place.

- **Item 2 closes.**
  Each of these changes the string's own run of the pool and returns the string itself.
  DELETE of a string still makes a fresh one, which ANSI allows: a simple string cannot get shorter.
- **Item 7 narrows.**
  The N- forms of the case conversions are present.
  NSTRING-UPCASE and its relatives take a string only, as ANSI says; given a symbol they signal a `type-error` naming `STRING`.
- **Item 6 covers the new bounds.**
  FILL, REPLACE and the N- forms given bounds that do not fit signal a `type-error` naming `INTEGER`.
