# DIV-0049: the printer writes strings only, with a subset of FORMAT

- **Status:** open
- **Date:** 2026-12-29
- **Step:** printer of values (`step-brief-language.md`, branch `cl-value-printer`)
- **Class:** `scope-decision`
- **Authority diverged from:** ANSI Common Lisp, chapters 21 and 22

## What diverged

1. **There are no streams, so nothing prints to one.**
   PRINT, PRIN1, PRINC, WRITE, TERPRI, FRESH-LINE and WRITE-STRING are absent, and FORMAT takes only NIL as its destination; T, a stream or a string with a fill pointer signals an `error`.
   PRIN1-TO-STRING, PRINC-TO-STRING, WRITE-TO-STRING and FORMAT NIL return the text as a fresh string.
2. **Only `*print-base*` and `*print-radix*` are printer variables.**
   `*print-escape*` is not a variable, though WRITE-TO-STRING's `:escape` works; `*print-circle*`, `*print-level*`, `*print-length*`, `*print-case*`, `*print-pretty*`, `*print-readably*`, `*print-array*` and `*print-gensym*` are not supported, and WRITE-TO-STRING takes no keyword for them.
   Both variables are special only once a program names them: the symbol table makes a symbol special when it interns either name, so DESCRIBE or a symbol table listing would not show them before then.
3. **The pretty printer is absent apart from the quote abbreviations.**
   A two-element list headed by QUOTE or FUNCTION is written `'x` or `#'x`, as SBCL writes it, but no line is ever broken, where SBCL's pretty printer breaks a list too long for its right margin.
   A backquoted form is written as the list it reads as, where SBCL writes it back with backquotes.
4. **A circular list makes printing fail.**
   With no `*print-circle*`, a list that contains itself has no end, and the printer stops with the plain error "printed text is too long" once its text is longer than the string pool, as does any text that long.
   SBCL without `*print-circle*` does not finish either.
5. **FORMAT knows eleven directives, with no modifiers and no parameters but `~R`'s base.**
   `~A`, `~S`, `~D`, `~B`, `~O`, `~X`, `~nR`, `~%`, `~&`, `~~` and a tilde before a newline are written; `~R` without a base, the column and padding parameters, the colon and at-sign modifiers, and every other directive, such as `~F`, `~{` or `~[`, signal an `error`.
   SBCL signals `sb-format:format-error`, a subtype of `error`, and finds a bad literal control string when it compiles the call rather than when it runs it.
6. **Unreadable objects are written without an identity.**
   A closure is `#<FUNCTION>`, a builtin `#<FUNCTION CAR>`, a condition `#<TYPE-ERROR>` and a restart `#<RESTART ABORT>`.
   SBCL adds an address in braces, and calls an interpreted closure `#<INTERPRETED-FUNCTION NIL {...}>`.
7. **The characters from 128 to 255 are written by their code.**
   `#\U80` to `#\UFF`, since a `cl` character is a byte (DIV-0042); SBCL writes the Unicode name of a Latin-1 character, such as `#\LATIN_CAPITAL_LETTER_E_WITH_GRAVE`.
8. **A symbol name is written between bars if it reads as a number, not if it is a potential number.**
   The test is the reader's number classifier, so a name such as `1+2`, a potential number by CLHS 2.3.1.1 that is not a number, is written without bars, where SBCL writes `|1+2|`; both read back as the same symbol.

## Why

A stream needs an object that keeps state between calls, and `cl` has no such object yet; strings are all the printer needs to be tested, and all FORMAT NIL needs.
The directives written are the ones that print the values `cl` has without layout; the rest are formatting the brief did not ask for.
An identity in an unreadable object's text could only be a heap index, which tells a reader nothing, and SBCL's address could not be compared with it anyway.

## Consequences

A test may pin each item.
The corpus compares printed text with `string=`, and checks only the start of an unreadable object's text.

## Revisit condition

Item 1 closes with streams, item 2 as each printer variable is added, item 3 with a pretty printer, item 4 with `*print-circle*`, item 5 as directives are added, item 6 if unreadable objects gain an identity worth printing, item 7 with characters beyond a byte, and item 8 if the printer tests potential numbers.

## 2026-12-31: string output streams

The streams step (`step-brief-language.md`, branch `cl-string-streams`) adds string output streams, and the printing functions that write to one (DIV-0051).

- **Item 1 narrows.**
  PRINT, PRIN1, PRINC, WRITE, TERPRI, FRESH-LINE, WRITE-STRING, WRITE-LINE and WRITE-CHAR write to a stream, and FORMAT takes `t` or a stream as its destination as well as `nil`.
  FORMAT to a string, which needs a fill pointer, still signals an `error`, and the only streams are string output streams.
- **Item 5 holds,** and `~&` now reads whether the stream it writes to is at the start of a line.
- **Item 6 widens** to streams, which print as `#<STRING-OUTPUT-STREAM>`.
