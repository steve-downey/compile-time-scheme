# BL-0016: standard names are looked up again for every top-level form

- **Status:** open — the name index is in and the builtins are installed once for a table type; the fixed ids wait for [BL-0021](BL-0021-algorithms-check-adoption.md)'s table; the owner's direction, 2026-12-31
- **Date:** 2026-12-30
- **Origin:** a survey of what compiling and running a program costs, asked for on 2026-12-30 alongside the language spine. The question was whether access to the standard library could take less space and lookup time, since it is fixed and known.
- **Frozen-tree impact:** none.

## What

The macro expander and the elaborator each resolve a fixed set of operator names through `symbol_table::find` (`src/smd/cl/symbol/symbol_table.hpp`), and they do so again for every top-level form.
The names are the two tables in `src/smd/cl/macroexpand/expand.hpp`, a dozen single `symbols.find` calls in the same file, and `operator_ids` in `src/smd/cl/elaborator/elaborate.hpp`, about 80 names in all.
`find` is a binary search over the interned entries ordered by name, so one lookup is cheap, but it is made for names whose ids never change.

Give the standard names (special operators, standard macros, builtins) a fixed prefix of the id space, with ids that are C++ constants.
`symbols.find("PROGN")` is then a constant and the expander's and elaborator's tables are not searched at all.
This touches `expand.hpp`, `elaborate.hpp`, `builtin.hpp` and `standard_symbols`.

## Why it is not done

The language spine is landing as a stack of pull requests that each touch `expand.hpp`, `elaborate.hpp` and `builtin.hpp`, so this change would conflict with every one of them.
The ids would come from the table of builtins in [BL-0021](BL-0021-algorithms-check-adoption.md), which has the builtins' arities and families and not yet their ids.

## Evidence

All numbers are from `g++-16 (GCC) 16.2.1 20261101` with `-std=gnu++26 -fsyntax-only`.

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

**What the index and the one install removed.**
`find` was a linear search over every entry, and each compile-time program installed the builtins again.
The first column is `main` at `6368d37`, before either change, and the second is the stack's branch at `1337822`, with both in.

| | Linear search | Index, one install |
| --- | --- | --- |
| One lookup | 81,900, for a name that is absent | about 5,500, averaged over lookups that mostly miss |
| Four-form factorial program | 39,976,960 | 8.9M, and 3.1M once for the install |

Of the 8,716,288 operations the program `1` cost, the expander added 5.9M and the elaborator 1.9M, which is 72 and 23 misses' worth.

**A cheaper comparison was not the fix.**
Before the index, a first prototype kept the linear search and tested the entry's length before comparing its name, so that almost no string comparison ran.
It removed a quarter of the operations and almost none of the time.
The other three quarters were the `std::ranges::find_if` call, its predicate lambda and `name_of`, run once for each entry.
The fix was an algorithm that reads fewer entries, not a cheaper step for each one.

**What is left for the fixed ids.**
Measured on the stack's branch at `1337822`, with the index in and the builtins installed once for a table type.
A lookup in a table that holds the 257 builtins costs about 5,500 operations: 4,000 lookups of eight names, most of them absent, cost 22.0M operations more than the install alone.
The expander and the elaborator look up the 80 or so names listed above for each top-level form, so that is about 0.44M operations a form.
The four-form factorial program costs 8.9M, not counting the install, so the lookups are about a fifth of it.
The install is 3.1M operations, once for a table type in a translation unit, and most of it is interning the names in the index's order.
Fixed ids would remove the lookups and that interning.

**Operations are not time.**
At `6368d37`, `-ftime-report` on the `1` probe gave 7.16 s in all, of which constant evaluation was 0.76 s and template instantiation 4.02 s.
On `src/smd/cl/eval/machine.test.cpp` constant evaluation was 43.75 s of 68.76 s at the Debug flags and 51.34 s of 182.06 s at the Asan flags.
So this item is worth most to the units that evaluate many programs, and to the memory they hold: about 14 MB of peak memory for each million operations, between the `1` probe and the four-form one.
What the one-program unit spends its time on is [BL-0018](BL-0018-compile-the-pipeline-once.md)'s subject.

## Open questions

- If a builtin's function slot is read from a constant table, `(defun car ...)` still has to overwrite it, as `install_builtins`' comment promises. Does that want an override layer, or do the slots stay in the table and only the ids become constants?
- `install_functions` takes its fast path only when the table holds exactly three names. Do the fixed ids keep that test, or replace it?
- Does Clang's step count move the same way? Not measured.

## Cost and risk

The fixed ids are a change across four files, and ids staying the identity of a symbol (decision D12) is what makes them safe.
They want `make test-matrix` and the conformance corpus.

## Decision criteria

The fixed ids are scheduled with [BL-0021](BL-0021-algorithms-check-adoption.md)'s table of builtins, once the spine's stack has landed, since that table is where the ids would come from.
[BL-0018](BL-0018-compile-the-pipeline-once.md) does not make this unnecessary: a module removes parsing and instantiation, and constant evaluation costs what it did.
