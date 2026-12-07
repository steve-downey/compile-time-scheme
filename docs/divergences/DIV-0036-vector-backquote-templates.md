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
