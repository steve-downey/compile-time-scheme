# BL-0016: standard names are looked up again for every top-level form

- **Status:** open — the index first, as a pull request of its own, and the fixed ids with [BL-0021](BL-0021-algorithms-check-adoption.md)'s table; the owner's direction, 2026-12-31
- **Date:** 2026-12-30
- **Origin:** a survey of what compiling and running a program costs, asked for on 2026-12-30 alongside the language spine. The question was whether access to the standard library could take less space and lookup time, since it is fixed and known.
- **Frozen-tree impact:** none.

## What

`symbol_table::find` (`src/smd/cl/symbol/symbol_table.hpp`) is a linear search over every entry.
The macro expander and the elaborator each resolve a fixed set of operator names through it, and they do so again for every top-level form.
The names are the two tables in `src/smd/cl/macroexpand/expand.hpp` (22 names at line 418, 25 at line 2454), a dozen single `symbols.find` calls in the same file, and `operator_ids` in `src/smd/cl/elaborator/elaborate.hpp` (21 names at line 353).
Most of those names are not in the program, so most of the searches miss, and a miss reads all 212 entries the builtins put there.

Two changes, the first to be made now and the second later.

**A name index.**
Keep the interned entries' indices ordered by name inside `symbol_table`, and search it with `lower_bound`.
This touches `symbol_table.hpp` alone, plus the order of `builtins` in `src/smd/cl/eval/builtin.hpp` if installing them is to stay cheap.

**Fixed ids.**
Give the standard names (special operators, standard macros, builtins) a fixed prefix of the id space, with ids that are C++ constants.
`symbols.find("PROGN")` is then a constant and the expander's and elaborator's tables are not searched at all.
This touches `expand.hpp`, `elaborate.hpp`, `builtin.hpp` and `standard_symbols`.

## Why it is not done

It was found by measurement on the day this was written.
The language spine is landing as a stack of pull requests that each touch `expand.hpp`, `elaborate.hpp` and `builtin.hpp`, so the fixed-ids change would conflict with every one of them.
So the index goes first, and the ids wait until that stack has landed.

## Evidence

All numbers are from `g++-16 (GCC) 16.2.1 20261101` on `main` at `6368d37`, with `-std=gnu++26 -fsyntax-only`.

**Method.**
GCC counts operations per constant evaluation and fails when the count passes `-fconstexpr-ops-limit`.
A probe file holds one `static_assert`, and a script bisects the limit to the smallest value under which the file compiles, to within half a percent:

```sh
ok() { g++-16 -std=gnu++26 -fsyntax-only -I src -fconstexpr-ops-limit=$1 \
       -fconstexpr-loop-limit=100000000 $2.cpp >/dev/null 2>$2.err; }
hi=1048576
until ok $hi $1; do hi=$((hi*4)); done
lo=$((hi/4)); [ $hi -eq 1048576 ] && lo=0
while [ $((hi-lo)) -gt $((hi/200+1)) ]; do
  mid=$(((lo+hi)/2)); if ok $mid $1; then hi=$mid; else lo=$mid; fi
done
echo "$1 ops~$hi"
```

A probe is `constexpr auto probe() -> bool { ... } static_assert(probe());` over `<smd/cl/conformance/driver.hpp>`.

**Where the operations go, for the program `1`.**
Each row adds one stage to the row above, with a `symbol_table<256, 2048>` and a `core_tree<192, 8>`.

| Through | Operations | Added |
| --- | --- | --- |
| `install_builtins` | 550,912 | |
| `read_datum` | 561,152 | 10,240 |
| `macroexpand::expand` | 6,455,296 | 5,894,144 |
| `elaborate_into` | 8,347,648 | 1,892,352 |
| `machine::run` | 8,372,224 | 24,576 |

`conformance::evaluate_program("1")` as a whole is 8,716,288.

**What a lookup costs.**
One hundred `find` calls for a name that is not there, after the install, cost 8,740,864 operations in all: 81,900 for each miss, or about 386 for each entry read.
The expander's 5.9M is 72 misses' worth and the elaborator's 1.9M is 23.

**It is paid for every form.**

| Program | Top-level forms | Operations |
| --- | --- | --- |
| `1` | 1 | 8,716,288 |
| `(car (cons 1 2))` | 1 | 9,060,352 |
| `(defun fact ...) (fact 10)` | 2 | 20,611,072 |
| `(defun fact ...) (fact 10) (fact 10) (fact 10)` | 4 | 39,976,960 |

The limit `src/smd/cl/CMakeLists.txt` sets is 134,217,728, so one constant evaluation has room for about thirteen forms.

**A cheaper comparison is not the fix.**
The first prototype tested the entry's length before comparing its name, so that almost no string comparison ran.
It removed a quarter of the operations and almost none of the time.
The other three quarters are the `std::ranges::find_if` call, its predicate lambda and `name_of`, run once for each entry.
The fix is an algorithm that reads fewer entries, not a cheaper step for each one.

**The index prototype.**
A `static_vector<int, MaxSymbols>` of interned entries ordered by name, searched with `std::ranges::lower_bound` and kept in order by `append_entry`.
Both prototypes were overlay copies of `symbol_table.hpp` ahead of `src` on the include path; nothing in the tree was edited.

| | As it is | Length test first | Name index |
| --- | --- | --- | --- |
| A miss | 81,900 | 58,800 | 6,900 |
| `install_builtins` | 550,912 | not measured | 2,916,352 |
| `1` | 8,716,288 | 6,627,328 | 3,899,392 |
| Four-form factorial | 39,976,960 | 31,129,600 | 11,960,320 |
| Four-form factorial, wall and peak memory | 8.87 s, 1.58 GB | 8.46 s, 1.49 GB | 7.18 s, 1.20 GB |

With the index, the form `1` costs about 1.0M operations after the install, where it costs 8.2M now.
The compile-time assertions of `symbol/symbol_table.test.cpp`, `eval/builtin.test.cpp` and `conformance/driver.test.cpp` pass with the index in place; the tests were not run.
The install grows because the builtins arrive in an order that is not the index's, and each one is rotated into place.

**What is left for the fixed ids.**
Measured on the stack's branch at `1337822`, with the index in and the builtins installed once for a table type.
A lookup in a table that holds the 257 builtins costs about 5,500 operations: 4,000 lookups of eight names, most of them absent, cost 22.0M operations more than the install alone.
The expander and the elaborator look up the 80 or so names listed above for each top-level form, so that is about 0.44M operations a form.
The four-form factorial program costs 8.9M, not counting the install, so the lookups are about a fifth of it.
The install is 3.1M operations, once for a table type in a translation unit, and most of it is interning the names in the index's order.
Fixed ids would remove the lookups and that interning.

**Operations are not time.**
`-ftime-report` on the `1` probe gives 7.16 s in all, of which constant evaluation is 0.76 s and template instantiation 4.02 s.
On `src/smd/cl/eval/machine.test.cpp` constant evaluation is 43.75 s of 68.76 s at the Debug flags and 51.34 s of 182.06 s at the Asan flags.
So this item is worth most to the units that evaluate many programs, and to the memory they hold: about 14 MB of peak memory for each million operations, between the `1` probe and the four-form one.
What the one-program unit spends its time on is [BL-0018](BL-0018-compile-the-pipeline-once.md)'s subject.

## Open questions

- If a builtin's function slot is read from a constant table, `(defun car ...)` still has to overwrite it, as `install_builtins`' comment promises. Does that want an override layer, or do the slots stay in the table and only the ids become constants?
- Should the index order by length and then characters, which compares more cheaply than lexicographic order?
- Should `builtins` be sorted where it is written, or should the installed table be a `constexpr` image that is copied (see [BL-0019](BL-0019-lisp-images-at-run-time.md))?
- `install_functions` takes its fast path only when the table holds exactly three names. Does either change keep that test, or replace it?
- Does Clang's step count move the same way? Not measured.

## Cost and risk

The index is about thirty lines in `symbol_table.hpp` and four bytes for each symbol of capacity.
It changes the block anchored `bc4cbac8-befd-44db-a89b-6b6be78b1714`, which decision D21 allows the step that owns the file.
The fixed ids are a larger change across four files, and ids staying the identity of a symbol (decision D12) is what makes them safe.
Either wants `make test-matrix`, and the fixed ids want the conformance corpus as well.

## Decision criteria

The index is to be done now, as a pull request of its own into `main`.
The fixed ids are scheduled with [BL-0021](BL-0021-algorithms-check-adoption.md)'s table of builtins, once the spine's stack has landed, since that table is where the ids would come from.
[BL-0018](BL-0018-compile-the-pipeline-once.md) does not make this unnecessary: a module removes parsing and instantiation, and constant evaluation costs what it did.
