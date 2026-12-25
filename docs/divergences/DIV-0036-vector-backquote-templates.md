# DIV-0036: vector backquote templates await executable vector storage

- **Status:** open
- **Date:** 2026-12-01
- **Step:** C5b
- **Class:** `scope-decision`
- **Authority:** `docs/cl-language-plan.md`, C5b; CLHS 2.4.6

C5b implements list backquote templates, including dotted lists and nested commas.
Vector templates such as `` `#(1 ,x) `` diagnose during expansion.
The reader retains vector syntax, but the evaluator has no executable vector representation.
This is the staging limit explicitly chosen by the language plan, rather than an expansion that silently returns the wrong data.

Revisit when vector value storage becomes executable, then add semantic and capacity witnesses against SBCL.

## 2026-12-25 — closed by the vectors lane

The first step of the vectors lane (`step-brief-language.md`, branch `cl-vectors`) makes a simple vector a value, so a vector template now expands.
A template with no comma in it is the literal vector, and one with a comma builds the list of its elements as a list template does and applies VECTOR to it, so `` `#(0 ,@xs) `` splices as a list template would.
Seven corpus cases in the `vectors` table cover templates, splicing, nesting and freshness, and SBCL 2.6.0 agrees with each.
A vector template calls APPLY and VECTOR by name, as a list template calls CONS and APPEND, so a program that redefines either changes what the template builds.
