# Printer of values

Start in a new worktree, branch `cl-value-printer`, on top of `cl-floats`, the floats of CLHS 12.1.4.
Its pull request stacks on that one's and retargets to `main` when it merges.
Code acceptance and posts remain separate; no step is complete until its post lands.

## Goal and merge criterion

`cl` computes every value the numeric tower names, and cannot write any of them as text.
The only printer, `smd::cl::printer::prin1`, prints datums, for the SBCL differential; a value reaches it only by going back to a datum, and a float comes out in scientific form where SBCL writes `1.5` (DIV-0048).
This step adds a printer of values and the functions that return what it writes, as strings, since `cl` has no streams:

- PRIN1-TO-STRING and PRINC-TO-STRING of every value `cl` has: integers of any size, ratios, floats, characters, strings, symbols and keywords, conses and lists, simple vectors, functions, and conditions as unreadable objects;
- WRITE-TO-STRING with the keyword arguments `:escape`, `:base` and `:radix`, and `*print-base*` and `*print-radix*` as special variables;
- integers and ratios in any base from 2 to 36, with the radix marker SBCL writes when `*print-radix*` is true;
- floats as CLHS 22.1.3.1.3 says: the shortest decimal that reads back as the same float, free-format between 10^-3 and 10^7 and in exponent form outside it, with the exponent marker only when the format is not `*read-default-float-format*`;
- FORMAT with a destination of NIL and the directives `~A`, `~S`, `~D`, `~B`, `~O`, `~X`, `~R` with a radix, `~%`, `~&` and `~~`, without their column and padding parameters.

Demonstrate red before implementation; check semantic results against SBCL, whose PRIN1-TO-STRING gives the expected strings.
The corpus's expectations are integers and booleans, so a case compares the printed string with `string=` against a literal.
Run compile, test, lint, Debug and Asan matrix legs, interface headers and transclusions.

## Exact file scope

- a new component under `src/smd/cl/eval/` that prints a value into the heap's string pool, and its test
- `src/smd/cl/eval/builtin.hpp`, `machine.hpp` and their tests; `value.hpp` only if a value needs a printed form it lacks
- `src/smd/cl/eval/floating.hpp`, whose `float_spelling` becomes the float printer's digit generator, and its test
- `src/smd/cl/macroexpand/datum_value.hpp`, if a float that goes back to source should use the new spelling
- `src/smd/cl/conformance/` corpus, corpus test, corpus slices in `CMakeLists.txt`, differential, driver and driver tests
- `docs/compiler_architecture.org`, `docs/divergences/`, `checklist.md`, `docs/cl-language-plan.md`, this brief

Make additional required file scope concrete before editing it.

## Satisfied dependencies

Floats: architecture custom ID `fd7b0dbb-ae86-4511-bc71-46383767274b` in `docs/compiler_architecture.org`, section "Floats".
Source anchors for that step's eventual post: the float type and its traits, `eval/floating.hpp`, `0bfa2bc7-142f-4677-a6bc-9062f9ace084`; arithmetic and powers, `06d3dbac-0290-449e-abc6-e9973f22a185`; literals, spellings and RATIONALIZE, `1d7ad190-9549-4716-b266-8af1633af3a0`; contagion and the numeric dispatch, `eval/builtin.hpp`, `c546888a-c171-4cfe-b05b-e66b32e60eec`.
`float_spelling` already finds the shortest digits that read back; `bignum.hpp` divides an integer of any size by a small one, which a radix printer needs.

## Design obligations

Say where printed text goes.
A string value is a handle into the heap's string pool, so printing makes a string there; say whether a value is printed straight into the pool or into a bounded buffer first, and what a value too long for either does.
A circular list must not loop the machine: `*print-circle*` is out of scope, so say what the printer does with one, and test it.

Say how printing a list or a vector iterates without C++ recursion: a nested list is a tree, so the printer needs the trampoline or an explicit stack, as the machine's walks do.
Each iteration is a fold, a range algorithm or the trampoline, not a raw loop (`docs/cpp-rules.md`).

Say how `*print-base*` and `*print-radix*` reach the printer: they are special variables, so their values are the machine's dynamic bindings at the call.
Converting a bignum to a base is repeated division by the base; say what it costs at compile time for the largest bignum the default pool holds, and measure it.

Escaping follows `:escape`: PRIN1 writes strings with their quotes and backslashes, characters as `#\c` with the names SBCL uses, and symbols with the bars a name that would not read back needs; PRINC writes neither.
Say which characters have names, and what PRINC of a symbol whose name has lowercase letters writes.

FORMAT's control string is a literal in nearly every program; say whether it is parsed each call or once, and what an unknown directive does.
An argument a directive cannot print, such as a list to `~D`, is printed as `~A` would, as CLHS 22.3.2.1 says.

Every answer an earlier step gave without an error must stay the same; DIV-0046's radix printer item and DIV-0048's printer item close with dated notes.
If new builtins are needed, say whether the symbol tables grow; they are 256 entries and 2,048 characters for 225 names and 1,818 characters.
Measure the largest corpus slice's peak memory in Debug against `cl-floats`, and keep every slice under about 4 GB.

Preserve I1/I2 when synthesizing source.
Do not draft the blog post as the implementing agent.

Final reading before C++ edits: `docs/cpp-rules.md`.
