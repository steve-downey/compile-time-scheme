# DIV-0041: list operations take lists only, and a subset of the library

- **Status:** open
- **Date:** 2026-12-13
- **Step:** sequence library, first step: lists (`step-brief-language.md`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, chapters 14 and 17

## What diverged

`cl` has EQUAL; FIRST through TENTH, REST, NTH, NTHCDR, LAST, LIST*, COPY-LIST and REVERSE; MEMBER, ASSOC and RASSOC; MAPCAR, MAPC, MAPCAN, MAPLIST and MAPL; REDUCE; and FIND, FIND-IF, POSITION, POSITION-IF, COUNT, COUNT-IF, REMOVE, REMOVE-IF and REMOVE-IF-NOT.
Within those, and around them:

1. **Lists are the only sequences.**
   FIND, POSITION, COUNT, REMOVE, REDUCE and REVERSE accept any sequence in ANSI, and a string or vector is a sequence.
   `cl` accepts a list and signals a `type-error` naming `LIST` for anything else, a string included.
2. **REMOVE has no `:count`.**
   A `:count` argument is an unrecognized keyword and signals a `program-error`, unless `:allow-other-keys` is true, in which case it is ignored.
   Without `:count`, `:from-end` makes no difference to REMOVE or COUNT, and both accept and ignore it.
3. **Many list functions are absent.**
   Among them: the -IF-NOT forms other than REMOVE-IF-NOT, MEMBER-IF, ASSOC-IF, RASSOC-IF, MAPCON, SOME, EVERY, NOTANY, NOTEVERY, DELETE and the other destructive functions, NCONC, NREVERSE, SUBST, SORT, SUBSEQ, SEARCH, MISMATCH, COPY-TREE, PAIRLIS, ACONS, and the set functions.
   A call to one is a call to an undefined function.
4. **An improper list is rejected before the walk begins.**
   A list argument to a function that walks it must be a proper list, and one that is not signals a `type-error` before any function is called.
   SBCL finds a dotted tail when it reaches it, so a function passed to MAPC runs for the elements before the tail and then the error is signaled; in `cl` it does not run at all.
5. **Bad bounding indices are a `type-error` naming `INTEGER`.**
   A `:start` or `:end` past the length, an `:end` before the `:start`, or an index that is not a nonnegative integer signals a `type-error` whose datum is the index.
   SBCL signals a more specific condition, a subtype of `type-error`.
6. **Some argument errors stay unsignaled.**
   REVERSE of a dotted list, and FIRST through TENTH or NTH reaching a dotted tail, are plain errors, which no handler can see; SBCL signals `type-error` for them.
   The machine reads a failed builtin's arguments again to name the one whose type was wrong, and a dotted tail inside an otherwise good list is not one argument's type.
7. **Circular lists are not detected.**
   A circular list given to any of these functions, or to LENGTH as before, walks until a capacity or the step budget runs out.
   `cl` has no RPLACD, but MAPCAN can make one by joining the same list twice, as it can in SBCL, where the result is undefined.

## Why

Strings and vectors are their own lanes in `docs/cl-language-plan.md`, so this step uses the one sequence `cl` already has.
The functions left out are the rest of the library, which later steps of this lane add on the same frame.
Checking a list before walking it keeps every walk a sequence of calls on known-good cells; the difference is visible only for a program that passes a dotted list and expects some calls to have run.

## Consequences

The strings and vectors lanes extend these functions to their sequences, at which point item 1 narrows.
Later steps of the sequence library add the functions item 3 names, and `:count`.
A test may pin any of these items.

## Revisit condition

Items 1 to 3 close as the sequence library and the strings and vectors lanes land.
Items 4 to 7 close if a program needs the SBCL behaviour.

## 2026-12-24: the rest of the list library

The sequence library's second step (`step-brief-language.md`, branch `cl-list-library`) adds `:count` to REMOVE and DELETE and their -IF forms, and these functions: FIND-IF-NOT, POSITION-IF-NOT, COUNT-IF-NOT, MEMBER-IF, MEMBER-IF-NOT, ASSOC-IF, ASSOC-IF-NOT, RASSOC-IF, RASSOC-IF-NOT, SOME, EVERY, NOTANY, NOTEVERY, MAPCON, NCONC, NREVERSE, DELETE, DELETE-IF, DELETE-IF-NOT, RPLACA, RPLACD, SUBSEQ, COPY-TREE, ACONS, PAIRLIS, SUBST, SORT, STABLE-SORT, UNION, INTERSECTION, SET-DIFFERENCE, ADJOIN and SUBSETP.

- **Item 2 is closed.**
  `:count` is accepted; a count of `nil` removes every match, a negative count removes none, and anything else that is not an integer signals a `type-error` naming `INTEGER`.
  With `:from-end` the last matches are the ones removed.
- **Item 3 is closed for the functions this step names, and stays open for the rest.**
  SEARCH and MISMATCH are still absent, with the other sequence functions that no step has named yet, among them REMOVE-DUPLICATES, SUBSTITUTE, MERGE, FILL, REPLACE, MAP, SUBLIS, NSUBST, TREE-EQUAL and the N- forms of the set functions.
  A call to one is a call to an undefined function.
- **Item 1 now covers the new functions too.**
  SOME, EVERY, NOTANY, NOTEVERY, SUBSEQ, SORT, STABLE-SORT, DELETE and their relatives take lists, and anything else signals a `type-error` naming `LIST`.
- **Item 6 gains one case.**
  PAIRLIS given lists of different lengths is a plain error, which no handler can see; SBCL signals a `simple-error`.
  The machine signals a `type-error` for a builtin's failure only when one argument's type is at fault, and here neither list is.
- **Item 7's remark about RPLACD is out of date.**
  `cl` now has RPLACA, RPLACD and NCONC, so a program can build a circular list directly; it is still not detected.
- **DELETE always copies.**
  ANSI lets DELETE reuse its argument's cells, and `cl` makes a fresh list as REMOVE does.
  This is not a divergence, since no program may depend on the reuse, but a program that inspects the argument afterwards sees it unchanged, where SBCL may have changed it.

## 2026-12-24: LENGTH and COPY-SEQ take strings

The first step of the strings and characters lane (`step-brief-language.md`, branch `cl-strings`) makes LENGTH accept a string, and adds COPY-SEQ, which takes a list or a string.
Anything else given to either signals a `type-error` naming `SEQUENCE`, where LENGTH used to name `LIST`.
Item 1 stays open for every other function this record lists: FIND, POSITION, COUNT, REMOVE and the rest still take lists only.
DIV-0042 records what the strings lane leaves out.

## 2026-12-24: the sequence functions take strings

The second step of the strings and characters lane (`step-brief-language.md`, branch `cl-string-sequences`) makes a string a sequence to FIND, POSITION, COUNT, REMOVE, DELETE and their -IF and -IF-NOT forms, to REDUCE, SOME, EVERY, NOTANY and NOTEVERY, and to REVERSE, NREVERSE and SUBSEQ.
It adds ELT, SEARCH, MISMATCH and CONCATENATE, which take lists and strings both.

- **Item 1 is closed for strings, apart from SORT and STABLE-SORT.**
  A function that returns a sequence returns a string for a string.
  Anything that is neither a list nor a string signals a `type-error` naming `SEQUENCE`; an improper list still names `LIST`, as item 4 says.
  SORT and STABLE-SORT still take lists only, and a string given to one signals a `type-error` naming `LIST`.
  Vectors stay out until they have a carrier.
  MEMBER, ASSOC, RASSOC, the MAP functions and the set functions take lists in ANSI too, so they are not part of this item.
- **Item 3 narrows.**
  SEARCH and MISMATCH are present, with `:test`, `:test-not`, `:key`, `:from-end` and the four bounds.
  REMOVE-DUPLICATES, SUBSTITUTE, MERGE, FILL, REPLACE, MAP and the other sequence functions no step has named are still absent.
- **CONCATENATE makes a list or a string only.**
  A result type other than the symbols `list` and `string`, such as `vector`, `simple-string` or `(string 3)`, signals an `error` where SBCL makes the sequence asked for.
  A `string` result whose elements include one that is not a character signals a `type-error` naming `CHARACTER`.
- **NREVERSE and DELETE of a string make a fresh string.**
  ANSI lets both reuse their argument, and no program may depend on whether they do; in `cl` a string cannot yet change (DIV-0042, item 2), so the argument is left as it was.
- **Walking a string costs a cell per character.**
  A function that walks a string first spells it as a fresh list of its characters, so each such call takes as many cons cells as the string has characters, and a string longer than the heap has room for is a plain error, as any other full heap is.
  SEARCH and MISMATCH copy the bounded part of each of their arguments the same way, lists included.

## 2026-12-25: the sequence functions take vectors

The first step of the vectors lane (`step-brief-language.md`, branch `cl-vectors`) makes a simple vector a sequence to every function the strings note above lists, and to LENGTH, ELT, COPY-SEQ and CONCATENATE.
DIV-0043 records what vectors leave out.

- **Item 1 is closed for vectors, apart from SORT and STABLE-SORT.**
  A function that returns a sequence returns a vector for a vector.
  SORT and STABLE-SORT still take lists only.
- **CONCATENATE makes a vector too.**
  It accepts the result types `vector` and `simple-vector`, and both make a simple vector of any element.
  Other result types still signal an `error`.
- **NREVERSE and DELETE of a vector make a fresh vector**, as they do for a string, because a vector cannot yet change (DIV-0043, item 2).
- **Walking a vector costs a cell per element**, as walking a string does: the walk visits a fresh copy of the vector's list of elements.

## 2026-12-30: MAP, MAP-INTO and COERCE

The sequence-library step that adds MAP, COERCE and EQUALP (`step-brief-language.md`, branch `cl-map-and-coerce`) adds MAP and MAP-INTO, over any number of lists, strings and vectors, and COERCE between them.

- **Item 3 narrows.**
  MAP takes the result types `nil`, `list`, `vector`, `simple-vector`, `string` and `simple-string`; any other signals an `error`.
  REMOVE-DUPLICATES, SUBSTITUTE, MERGE and the other sequence functions no step has named are still absent.
- **Item 4 holds for MAP and MAP-INTO.**
  A dotted list among the sources, or a dotted list as MAP-INTO's result, signals a `type-error` before the function is called.
- **CONCATENATE accepts `simple-string`.**
  It reads its result type as MAP and COERCE do, so `simple-string` makes a string; a compound type such as `(string 3)` still signals an `error`.
