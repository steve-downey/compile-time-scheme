# DIV-0044: SETF stores only into the built-in places, through functions a program can see

- **Status:** open
- **Date:** 2026-12-25
- **Step:** places and SETF, first step: SETF of the built-in places (`step-brief-language.md`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, 5.1 and SETF

## What diverged

`cl` has SETF of a variable, lexical or special, and of CAR, CDR, FIRST through TENTH, REST, NTH, ELT, SVREF, AREF of one index, CHAR and SCHAR.
It takes any even number of arguments, stores each pair in turn, and returns the last object stored, or `nil` with none.
Within that, and around it:

1. **No other form is a place.**
   SETF of any other form is an error when the program is expanded, with the message "setf place is not supported".
   ANSI expands a macro in a place, and calls the function named `(setf name)` for any other operator; SBCL signals `undefined-function` for one that has none, when the form runs.
   So DEFSETF, DEFINE-SETF-EXPANDER, GET-SETF-EXPANSION, setf functions, and SETF of VALUES, GETF, GETHASH, SYMBOL-VALUE and the rest are absent, and a macro call is not expanded as a place.
2. **The macros that read and write a place are absent.**
   PSETF, INCF, DECF, PUSH, POP, ROTATEF and SHIFTF need a place's arguments bound to temporaries, and the next step adds them.
   FILL, REPLACE and the destructive string functions are absent too.
3. **The expansion calls functions by name, and a program can call them.**
   A place on a list becomes `(car (rplaca cell object))` or `(cdr (rplacd cell object))`, with NTHCDR for NTH and SECOND through TENTH.
   ELT, SVREF, AREF, CHAR and SCHAR become calls of `%SET-ELT`, `%SET-SVREF`, `%SET-AREF` and `%SET-CHAR`, builtins a program can call or redefine, as it can `%HANDLER-BIND`.
   A program that redefines CAR, RPLACA or one of those builtins changes what SETF does; ANSI makes redefining CAR or RPLACA undefined.
4. **Some errors come at expansion, and some name a different condition.**
   An odd number of arguments, a place with the wrong number of arguments, and a place that is not supported are errors when the program is expanded, so HANDLER-CASE in the program cannot catch them, and they are errors even in code that never runs.
   SBCL signals the first two when it expands the form and the third when it runs.
   SETF of NTH or SECOND through TENTH past the end of a list signals a `type-error` from RPLACA, naming `CONS`, with `nil` as the datum.
   SETF of ELT, SVREF, AREF or CHAR with a bad index signals a `type-error` naming `INTEGER`, as reading one does (DIV-0043 item 5).
5. **Storing into a literal is allowed.**
   ANSI makes it undefined (CLHS 3.7.1).
   In `cl` each evaluation of a string or vector literal makes a fresh object (DIV-0042 item 3, DIV-0043 item 3), so a store changes only the object that evaluation made, and the next evaluation makes the literal afresh.
6. **NREVERSE and DELETE of a string or a vector still make a fresh one.**
   ANSI allows that, and nothing in this step needs them to work in place.

## Why

`cl` has no function names that are lists, so `(setf car)` cannot name a function.
Expanding into calls instead keeps every place's arguments and the object evaluated once, left to right, by the ordinary rule for a call, and binds no temporary, so the expansion captures no name of the program's (DIV-0006).
A store builtin takes the place's arguments and the object, checks the types and the index, and returns the object, so it needs no new core node and no new machine frame.
The list places need no builtin at all, since RPLACA and RPLACD already store, and CAR and CDR read the object back.

## Consequences

A program that uses a place outside the list above, or one of the macros of item 2, cannot be written.
A program that catches an error from a malformed SETF, or relies on SBCL's condition for SETF of NTH past the end, gets a different answer.
A test may pin any of these items.

## Revisit condition

Item 2 closes for the macros with the next step, which has to bind a place's arguments to fresh temporaries.
Item 1 narrows if a place is needed that cannot be written as a call, or when `cl` has setf functions.
Item 5 closes with DIV-0042 item 3, when a literal is made once.

## 2026-12-25: the macros that read and write a place

The second step of the places lane (`step-brief-language.md`, branch `cl-place-macros`) adds INCF, DECF, PUSH, POP, PSETF, ROTATEF and SHIFTF, over the places SETF stores into.

- **Item 2 narrows.**
  Those seven macros now exist.
  PUSHNEW, DEFINE-MODIFY-MACRO, FILL, REPLACE and the destructive string functions are still absent.
- **Item 3 covers them.**
  Each expands into SETF's storing form and a call of the place's own reader, so a program that redefines CAR, RPLACA or a store builtin changes what they do too.
- **Item 4 covers them.**
  A wrong number of arguments to any of them, an odd number to PSETF, or a place that is not supported is an error when the program is expanded, and HANDLER-CASE cannot catch it.
  The messages name the macro where the macro's own arguments are wrong, and SETF where the place is.
- INCF and DECF of a sum outside `int` are undefined, as `+` and `-` are; DIV-0045 records that.

## 2026-12-26: PUSHNEW, and the functions that change a sequence in place

The third step of the sequence library (`step-brief-language.md`, branch `cl-destructive-sequences`) adds PUSHNEW, FILL, REPLACE and the N- case conversions, and makes NREVERSE of a string or a vector work in place.

- **Item 2 narrows.**
  PUSHNEW expands as PUSH does, into SETF's storing form, with ADJOIN in place of CONS and its keyword arguments passed on in the call.
  DEFINE-MODIFY-MACRO is still absent.
- **Item 4 covers PUSHNEW.**
  PUSHNEW with no place, or with an odd number of keyword arguments, is an error when the program is expanded; an unknown keyword is an error from ADJOIN when the form runs.
- **Item 6 changes.**
  NREVERSE of a string or a vector now changes it and returns it.
  DELETE of a string or a vector still makes a fresh one.
