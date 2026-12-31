# BL-0020: every core node is as wide as the widest lambda list

- **Status:** open
- **Date:** 2026-12-30
- **Origin:** a survey of what compiling and running a program costs, asked for on 2026-12-30 alongside the language spine. Measuring how much space the standard library takes showed that it is not where the space goes.
- **Frozen-tree impact:** none.

## What

`core_lambda` (`src/smd/cl/core/ast.hpp`) holds its parameter lists inside the node: four `static_vector`s of 64, 64, 128 and 128 entries, sized by `max_lambda_params`.
A node is a variant, so every node is as wide as that one alternative, whether it is a lambda or a fixnum.

Move the lists out of the node into a pool the tree owns, and leave an offset and a count behind, as `symbol_table` does with the characters of its names.
`core_string` and `core_rational` hold 128 characters each in the same way, and could go to the same kind of pool.

The files are `src/smd/cl/core/ast.hpp`, the elaborator that fills the lists, and the machine that reads them.

## Why it is not done

Nothing fails because of it.
In constant evaluation the width is nearly free, and nothing yet runs an image at run time, where it is not.

## Evidence

`g++-16 (GCC) 16.2.1 20261101` on `main` at `6368d37`; each number is a `sizeof` printed by a small program over the headers.

| Type | Bytes |
| --- | --- |
| `conformance::program_report` | 548,176 |
| `core::core_tree<192, 8>` | 506,892 |
| `eval::heap` at the default limits | 26,644 |
| `eval::symbol_table<256, 2048>`, all 209 builtins included | 14,344 |

| Core alternative | Bytes |
| --- | --- |
| `core_lambda` | 2,588 |
| `core_string` | 132 |
| `core_rational` | 132 |
| every other alternative | 8 or fewer |

A `core_tree<1, 8>` is 2,652 bytes, so a node costs about 2,640 and 192 of them make the half megabyte.
Without `core_lambda` the widest alternative is 132 bytes.

**Where it shows.**
A `main` that names one `constexpr` image compiles to a 759 KB object at `-O2` ([BL-0019](BL-0019-lisp-images-at-run-time.md)).
Resuming from an image copies it.

**Where it does not.**
Zero-initialising a `core_tree<192, 8>` in constant evaluation costs 65,024 operations, against the millions a form costs ([BL-0016](BL-0016-standard-name-lookup.md)).
Whether the width costs compile-time memory was not measured.

[BL-0002](BL-0002-compile-time-arena-sizing.md) found the same shape in the earlier tree, where `MaxList` set the node's size, and was closed when decision D14 took capacities out of type identity.
D14 holds here: `max_lambda_params` is a constant and not a template parameter.
The dead capacity came back all the same, because the constant is still storage inside each node.

## Open questions

- One pool for parameter names, bindings, specials and declarations, or one each?
- Does a pool keep "every expression remains visible to tree traversals", which `core_lambda`'s comment promises for initialiser forms? The initialisers are child ordinals already, so only names and flags would move.
- Do strings and rationals move in the same step, or wait until something needs it?
- What should the pool's capacity be, and is it a parameter of the tree like `MaxNodes`?

## Cost and risk

Medium.
`core_lambda` is read wherever a closure is entered, so the machine's parameter binding changes with it, and the elaborator's lambda-list code is among the longest in the tree.
It wants `make test-matrix` and the conformance corpus.

## Decision criteria

Schedule it with [BL-0019](BL-0019-lisp-images-at-run-time.md), when an image is something a program carries at run time.
Until then it costs little, and it should not be done for its own sake.
