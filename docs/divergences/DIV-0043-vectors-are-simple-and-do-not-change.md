# DIV-0043: vectors are simple, of one dimension, and do not change

- **Status:** open
- **Date:** 2026-12-25
- **Step:** vectors, first step: simple vectors as values and as sequences (`step-brief-language.md`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, chapter 15, and 2.4.8.3

## What diverged

`cl` has the `#(...)` literal, VECTOR, VECTORP, SIMPLE-VECTOR-P, SVREF, AREF of one index, and MAKE-ARRAY of one dimension with `:initial-element` or `:initial-contents`.
The sequence functions take a vector, as DIV-0041's note of the same date lists.
Within those, and around them:

1. **Every array is a vector, and every vector is simple.**
   MAKE-ARRAY of a list of more than one dimension signals an `error`, and AREF takes one index.
   There are no fill pointers, no adjustable or displaced arrays, and no specialized element types.
   MAKE-ARRAY rejects `:element-type` as an unknown keyword, with a `program-error`, where SBCL would make a string for `character`; it rejects `:fill-pointer`, `:adjustable` and the rest the same way.
   ARRAYP, ARRAY-DIMENSIONS, ARRAY-RANK, ARRAY-DIMENSION, ARRAY-TOTAL-SIZE and the other array functions are absent.
2. **A vector's elements never change.**
   `cl` has no SETF, so `(setf (svref v i) x)` cannot be written, and FILL, REPLACE, VECTOR-PUSH and VECTOR-POP are absent.
   NREVERSE and DELETE of a vector make a fresh vector, which ANSI allows.
3. **Each evaluation of a vector literal makes a fresh vector.**
   ANSI makes a literal one object, as DIV-0042 item 3 says of strings; in `cl` two evaluations give vectors that are not EQ, and each takes room in the heap.
   A quoted vector behaves the same, as a quoted list does.
4. **MAKE-ARRAY with no initial element fills with `nil`.**
   ANSI leaves the elements undefined, and SBCL fills a simple vector with `0`.
5. **A bad index is a `type-error` naming `INTEGER`.**
   SVREF, AREF or ELT given an index past the end signals a `type-error` whose datum is the index; SBCL signals a more specific condition.
6. **Reading an element takes time in proportion to its index.**
   A vector is a header cell over a list of its elements in the cons pool, so SVREF and AREF walk to the element they read.
   A walk over a vector, as FIND or REMOVE makes, copies its list first, a cell per element.
7. **Many vector and sequence functions are absent.**
   Among them: EQUALP, MAP, COERCE, SORT and STABLE-SORT of a vector, ROW-MAJOR-AREF, VECTOR-PUSH-EXTEND, and TYPEP and TYPE-OF of the vector types.
   SORT given a vector signals a `type-error` naming `LIST`.

## Why

A vector kept in the cons pool needs no new heap capacity: the heap's three pools, its type and every machine type that names a capacity stay as they were (decision D14).
The header cell gives each vector its identity, the empty vector included, and holds the length so LENGTH does not walk.
The cost is item 6, which is the same cost a list has, and no program in the corpus is large enough to feel it.
Without SETF there is no way to write a change to a vector, so the list of elements is never changed in place once the vector is made, and a walk may read it freely.
The array functions and specialized arrays belong to a later step that has more than one kind of array to tell apart.

## Consequences

A program that changes a vector, uses more than one dimension, or asks for a specialized array cannot be written or signals an error.
A program that compares a literal with itself by EQ across evaluations gets a different answer from SBCL.
A test may pin any of these items.

## Revisit condition

Item 2 closes with SETF of SVREF and AREF, which can replace an element of the list in place.
Item 6 closes if a program needs constant-time reads, which would put vectors in a pool of their own.
Items 1 and 7 narrow as later steps add arrays of other kinds.
Item 3 closes when literals are made once, when the program is elaborated, with DIV-0042 item 3.

## 2026-12-25: SETF stores into a vector

The first step of the places lane (`step-brief-language.md`, branch `cl-setf`) adds SETF of SVREF, AREF and ELT, which DIV-0044 records.
A store replaces the car of the cell that holds the element in the vector's own list.
Every builtin that makes a vector builds a fresh list for it, and a walk over a vector copies its list first, so no other object shares the list and none sees the change.

- **Item 2 narrows.**
  A vector's elements can now change, through SETF.
  FILL, REPLACE, VECTOR-PUSH and VECTOR-POP are still absent, and NREVERSE and DELETE of a vector still make a fresh one.
- **The reason a walk may read the list freely changes.**
  It was that nothing could change the list; now it is that the walk reads a copy.

## 2026-12-26: the functions that change a vector in place

The third step of the sequence library (`step-brief-language.md`, branch `cl-destructive-sequences`) adds FILL and REPLACE, and makes SORT, STABLE-SORT and NREVERSE take a vector and change it in place.

- **Item 2 narrows.**
  FILL and REPLACE store into the cars of the vector's own list, and NREVERSE relinks that list, so each returns the vector itself.
  DELETE of a vector still makes a fresh one, which ANSI allows, and VECTOR-PUSH and VECTOR-POP are still absent, since there are no fill pointers.
- **Item 6 gains two costs.**
  SORT and STABLE-SORT of a vector, or of a string, sort a fresh list of the elements and store them back, so a sort takes a cell per element that the heap never gets back.
  The copy keeps the vector whole while the predicate runs; sorting the vector's own cells would cut its list into runs that a predicate reading the vector would walk off.
  REPLACE of a list or a vector into itself, written to later positions than it reads, finds each pair of cells by walking from the head, so it takes time in proportion to the square of the length.
- **Item 7 narrows.**
  SORT and STABLE-SORT take a vector, and SORT given an object that is no sequence names `SEQUENCE`.

## 2026-12-30: MAP, COERCE, EQUALP and the vector types

The sequence-library step that adds MAP, COERCE and EQUALP (`step-brief-language.md`, branch `cl-map-and-coerce`) adds them for vectors with the other sequences.

- **Item 7 narrows.**
  EQUALP, MAP, MAP-INTO and COERCE take vectors, and TYPEP answers VECTOR, SIMPLE-VECTOR, ARRAY and SIMPLE-ARRAY, all of which a vector is.
  TYPE-OF of a vector is SIMPLE-VECTOR, with no length (DIV-0050).
  ROW-MAJOR-AREF, VECTOR-PUSH-EXTEND and the other array functions are still absent.
- **Item 6 gains two costs.**
  MAP over a vector walks a fresh copy of its elements, as every sequence function does, and so do COERCE of a vector to a list and EQUALP of two vectors, or of a vector and a string, of the same length.
  MAP-INTO stores into the cells of the vector's own list and copies nothing of the result.
