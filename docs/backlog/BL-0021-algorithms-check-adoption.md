# BL-0021: what the algorithms-check plugin finds in the live tree

- **Status:** open — the checks have a local target, `make algorithm-checks`, and no gate; a builtin's row states its arity and families; the markers, the loops, the rest of the table and the single dispatch are still to do; the owner's direction, 2026-12-31
- **Date:** 2026-12-30
- **Origin:** a survey asked for on 2026-12-30 alongside the language spine, which included running the clang-tidy plugin from the `algorithms-check` repository over this tree to look for places a contemporary library tool would serve.
- **Frozen-tree impact:** none.

## What

The plugin's gates report 59 findings in the headers of `src/smd/cl`, `src/smd/kit` and `src/smd/fixpoint`: 25 raw loops and 34 `switch` statements over an enumeration.
Three pieces of work follow, and they need not be one step.

**Finish the markers.**
Nine loops already carry `// substrate generic algorithm:` and are reported only because the reason does not open with a kind.

**Decide the sixteen unmarked loops.**
Each becomes a named algorithm or gets a marker that says why it is not one.

**Put the builtins in one table.**
Most of the switches are over `builtin_op`, and between them they restate what one row for each builtin could say once: its name, its arity, its family and the type its arguments must have.
With those in rows, one switch is left to select what a builtin does, and it can go without a `default:`, so that the compiler reports a builtin that has no case.

The table is started.
A row of `builtins` states its builtin's arity and the families it is in, and a row cannot be built without them.
`arity_of` and the nine predicates that read a family from where the operation stands in the enumeration now read the row, which `row_of` finds from the operation without a search.
Still to go into rows are the arity message, the type the arguments must have, the ends a trim removes and where a store goes.
The functions that map a run of operations onto another enumeration by offset still depend on the order: `rounding_of`, `float_rounding_of`, `char_order_of`, `string_order_of`, `case_conversion_of` and `slot_read_by`.
The layers of dispatch are untouched, and each is still a switch with a `default:`.

The checks themselves are set up: `.clang-tidy` names them, and `make algorithm-checks` runs them over every header under `src/smd` where `ALGORITHMS_CHECK_PLUGIN` names the plugin, and does nothing where it is not set.
They are not in pre-commit or in CI.

## Why it is not done

The run was a survey.
The plugin is built against one LLVM on one machine, and this repository does not build it.
The first part of the builtin table was written while the language spine's pull requests were open, at the owner's direction.
It changes every row of `builtins`, so a spine branch that adds a builtin meets it in a merge; a row in the old two-field form does not compile against the new row type, so a bad merge is the compiler's to catch.

## Evidence

`clang-tidy-23` (LLVM 23.1.9) with the plugin built from `algorithms-check` at `39a8a82`, over one translation unit that includes all 91 headers:

```sh
clang-tidy-23 -load=$PLUGIN/libalgorithms_check.so -checks='-*,algorithms-*' \
    --header-filter="$PWD/src/smd/.*" all.cpp -- \
    -std=gnu++26 -stdlib=libstdc++ -I src -I vendor/execution/include
```

It takes 14 seconds.
Clang 23 parses the tree with libstdc++ from GCC 16.
The test files were not scanned.

| Check | Findings |
| --- | --- |
| `algorithms-no-raw-loops` | 25 |
| `algorithms-no-raw-switch` | 34 |
| `algorithms-no-index-only-iota` | 0 |
| `algorithms-no-neighbour-read` | 0 |
| `algorithms-no-raw-for-each` | 0 |
| `algorithms-no-raw-link-walk` | 0 |
| `algorithms-no-stream-formatting` | 0 |
| `algorithms-no-type-dispatch` | 0 |

The census counts 13 uses of `std::views::iota`, 5 of `for_each` and one neighbour read, and the gates pass all of them.

On `main` at `b57200c` with pull requests #122 to #125 merged in, `make algorithm-checks` reads 95 headers and reports 25 loops and 48 switches.
Clang also rejects one initializer there that GCC accepts, `log2_of_e` in `eval/builtin.hpp`, which calls `std::exp` in a constant expression.
The target prints such an error and counts it, and goes on to report what clang could read.

With arity and families in the rows it reports 47 switches.
The four-form factorial program of [BL-0016](BL-0016-standard-name-lookup.md) costs 8,888,320 constant-evaluation operations with the switch and with the rows, to the half of one percent the bisection resolves, so reading a row is neither cheaper nor dearer there.

**Loops whose marker has no kind, 9.**
`kit/foundation/static_vector_instances.hpp` (4), `cl/foundation/topo_fold.hpp` (2), and one each in `kit/foundation/static_vector.hpp`, `kit/foundation/fold_left_short.hpp` and `kit/foundation/trampoline.hpp`.

**Loops with no marker, 16.**
`cl/conformance/driver.hpp` (4), `cl/conformance/sbcl_oracle.hpp` (3), `cl/foundation/tagged_tree.hpp` (2), `kit/foundation/induced_monoid.hpp` (2), `kit/parser/repeat.hpp` (2), and one each in `cl/foundation/topo_fold.hpp`, `cl/reader/token.hpp` and `kit/parser/cursor.hpp`.

**Switches, 34.**
`cl/eval/builtin.hpp` (15), `cl/eval/machine.hpp` (10), `cl/eval/text.hpp` (3), `cl/elaborator/elaborate.hpp` (3), and one each in `cl/printer/prin1.hpp`, `cl/reader/detail/sharpsign.hpp` and `cl/reader/detail/token_datum.hpp`.
All fifteen in `builtin.hpp` are over `builtin_op`, among them `arity_of`, whose switch at line 419 has 80 case labels.
`builtins` at line 566 is already a table, of names and operations only.

**Why there are so many switches over `builtin_op`.**
A builtin is an enumerator and nothing more, so every other fact about one is written as a function from the enumerator.
Six of the fifteen switches state such facts: `arity_of`, `arity_message`, `numeric_argument_type`, `argument_type_failure`, `trimmed_ends_of` and `stores_into`.
Three of the machine's ten do the same: `walk_base`, `negates` and `walk_keywords_of`.
The other nine in `builtin.hpp` select what a builtin does, in layers.
`apply_builtin` has 47 labels and hands the rest to `apply_numeric`, `apply_text_operation` or `apply_list_operation`, and `apply_numeric` hands on again to `apply_fixnum`, `apply_rational` or `apply_integer`.
Each layer switches on the same enumerator, and its `default:` means that the builtin belongs to another layer.
Selecting one of 209 behaviours needs a switch, or a table of functions, once for each call.
The facts are data and need none.

**What the count hides.**
All fifteen switches have a `default:`, so `-Wswitch`, which `-Wall` turns on, never reports an enumerator that has no case.
`arity_of` lists the exceptions: 80 labels for 209 builtins, and a `default:` at line 515 that answers one argument exactly once three family tests have failed.
A builtin left out of it is taken to be unary, and nothing says so.
Seven predicates decide a builtin's family by where its enumerator stands in the declaration, in 13 comparisons of `static_cast<int>(op)`: `walks_list`, `maps_lists`, `compares_sets`, `is_numeric`, `converts_in_place`, `takes_sequences` and `handles_text`.
Moving an enumerator moves it between families.
So a new builtin is an enumerator, a row, a place in the order, a case in one of the layers and often a case in `arity_of`, and nothing checks any of these against the others.
The numbers grow with the language: at `e851f60` the table has 223 rows, `arity_of` has 89 labels, and `builtin.hpp` has 17 switches and 15 such comparisons.

**A named algorithm is not free in constant evaluation.**
`symbol_table::find` is a `std::ranges::find_if` with a lambda, and it costs about 386 operations for each entry it reads.
Testing the length before comparing the name, which removes nearly all of the string comparison, took off a quarter of that.
The rest is the algorithm's and the lambda's own machinery, run once for each element.
`std::ranges::lower_bound` over an ordered index did the same job in a twelfth of the operations.
So where a loop runs inside constant evaluation, which algorithm it becomes matters more than at run time, and a gate that asks for a named algorithm should not be read as asking for the first one that fits.
The measurements are in [BL-0016](BL-0016-standard-name-lookup.md).

## Open questions

- Does the plugin's list of kinds (`implements`, `scatter`, `effect walk`, `tree walk`, `cursor scan`, `awaiting rewrite`) fit the nine marked loops, or does this tree set its own with the `Kinds` option?
- Which switches are honest eliminators that want the `// enumeration eliminator:` marker, and which want a table? The machine's switches over a frame's stage are likely the first kind.
- Does one switch with no `default:` replace the layers, or does each family keep its own over an enumeration of its own?
- An enumerator added at the end of `builtin_op` with no row is not reported: the check pairs the rows with the operations numbered below the number of rows. Such a builtin has no name and cannot be called. Does the enumeration want a count, or does this wait for reflection?
- Does the builtin table carry the fixed symbol ids of [BL-0016](BL-0016-standard-name-lookup.md) as well?
- Should the test files be held to the same gates?

## Cost and risk

The nine markers are an edit to comments.
The sixteen loops are small and separate, a file at a time.
The builtin table is the large piece: it rewrites the top of `builtin.hpp` and the dispatch in `machine.hpp`, and wants `make test-matrix` and the conformance corpus.

## Decision criteria

Finish the markers whenever those files are next open, since it is true on its own.
The rest of the table and [BL-0016](BL-0016-standard-name-lookup.md)'s fixed ids want the same rows, and come next.
The checks stay a local `make` target, and a gate is reconsidered only if the plugin can be had on the CI runner.
