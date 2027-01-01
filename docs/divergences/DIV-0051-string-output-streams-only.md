# DIV-0051: the only streams are string output streams

- **Status:** open
- **Date:** 2026-12-31
- **Step:** streams: string output streams (`step-brief-language.md`, branch `cl-string-streams`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, chapter 21, and SBCL 2.6.0 as the corpus oracle

## What diverged

1. **Every stream is a string output stream.**
   There are no file, input, broadcast, two-way, echo, synonym or concatenated streams, and no string input streams, so WITH-INPUT-FROM-STRING, MAKE-STRING-INPUT-STREAM, READ-CHAR, READ-LINE and OPEN are absent.
   MAKE-STRING-OUTPUT-STREAM takes no `:element-type`, and FINISH-OUTPUT, FORCE-OUTPUT, CLEAR-OUTPUT, WRITE-SEQUENCE, STREAM-ELEMENT-TYPE, FILE-POSITION and PPRINT are absent.
2. **`*standard-output*` is a string output stream, and nothing reaches a terminal.**
   The first time a program reads `*standard-output*` or writes to it while it has no value, the machine makes a string output stream its global value.
   Text written to it collects there, in a compile-time evaluation and in the runtime program alike, until the program reads it with GET-OUTPUT-STREAM-STRING; the runtime program does not copy it to the process's standard output.
   `*standard-input*`, `*error-output*`, `*trace-output*`, `*query-io*`, `*debug-io*` and `*terminal-io*` are not variables.
3. **The stream designator `t` names `*standard-output*` for every function.**
   CLHS says `t` names `*terminal-io*` for the output functions and `*standard-output*` only for FORMAT; `cl` has no terminal, so `t` means `*standard-output*` throughout, as `nil` does.
4. **`*standard-output*` can be bound to an object that is not a stream.**
   The `type-error` comes when a function writes to it, where SBCL declares the variable's type and signals the error at the binding.
5. **Writing to a closed stream signals a plain `error`.**
   SBCL signals `sb-int:closed-stream-error`, a `stream-error`; `cl` has neither condition type.
   GET-OUTPUT-STREAM-STRING of a closed stream still returns the text written before CLOSE, as SBCL's does.
6. **WITH-OUTPUT-TO-STRING closes its stream on exit, however the body exits, and takes no string argument.**
   CLHS says the macro closes the stream; SBCL leaves it open, so OPEN-STREAM-P of a stream kept past the form answers NIL in `cl` and T in SBCL.
   A string argument, which needs a string with a fill pointer, and `:element-type` are diagnosed when the form is expanded.
7. **FORMAT to a string is still an error.**
   CLHS lets FORMAT write to a string with a fill pointer, and `cl` has no fill pointers.
8. **EQUALP compares streams by identity.**
   SBCL's EQUALP compares a stream's slots as it compares a structure's, so two fresh streams are EQUALP there and not in `cl`.
9. **TYPE-OF a stream is STRING-STREAM, and a stream prints as `#<STRING-OUTPUT-STREAM>`.**
   SBCL returns its own `SB-IMPL::STRING-OUTPUT-STREAM` and prints that name with an address; DIV-0050 and DIV-0049 item 6 cover the same kind of difference for other values.

## Why

A string output stream is the one stream a program running inside a compiler can use for anything: there is no file system, no terminal and no input to read.
It is also the stream that lets a program's printing be collected and tested, which is what FORMAT to a stream and the printing functions need.
Following CLHS where SBCL departs from it, in closing WITH-OUTPUT-TO-STRING's stream, keeps the semantics checkable without an implementation's own choices.

## Consequences

A test may pin each item.
The corpus binds `*standard-output*` before writing to it, so the SBCL differential never writes to SBCL's real standard output.
It does not test OPEN-STREAM-P of WITH-OUTPUT-TO-STRING's stream after the form, the `t` designator for anything but FORMAT, or EQUALP of two streams, where `cl` and SBCL differ.

## Revisit condition

Item 1 closes as other kinds of stream are added, string input streams first; item 2 and item 3 if the runtime program gains a terminal; item 4 with declared variable types; item 5 with `stream-error`; item 6's string argument and item 7 with fill pointers; item 8 with structures; item 9 with the type system DIV-0050 waits for.
