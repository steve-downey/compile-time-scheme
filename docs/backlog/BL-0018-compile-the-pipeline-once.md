# BL-0018: every test unit instantiates and compiles the whole pipeline

- **Status:** open — the compiled entry point is in and the corpus test calls it, and the build is no shorter until a second unit does; the module is later; the owner's direction, 2026-12-31
- **Date:** 2026-12-30
- **Origin:** a survey of what compiling and running a program costs, asked for on 2026-12-30 alongside the language spine. The question was whether C++ modules could separate the compilation.
- **Frozen-tree impact:** none.

## What

`cl` is header-only, and the pipeline is templates over its capacities.
So every unit that evaluates a program parses the headers, instantiates the reader, expander, elaborator and machine, and, if it also runs a program at run time, optimises and emits all of them.

Compile the pipeline once for the default capacities, and let a unit that wants only those call it.
Two forms, the compiled entry point first and the module after it:

**A compiled entry point.**
This is done.
`conformance::run_program`, defined in `compiled_driver.cpp`, is `evaluate_program` at the default capacities, and is neither a template nor inline.
`conformance::evaluate_or_run_program` is `evaluate_program` in a constant evaluation and a call to `run_program` at run time, for a predicate that a `static_assert` and a run-time check both ask.
`corpus.test.cpp` runs every case through `run_program`, and compiles neither the elaborator nor the machine.
It still compiles the reader and the expander, for its check that expansion leaves a macro-free form unchanged.
The library is `cl.conformance.compiled`; it is not installed, and it is built only for a target that links it.

**A wrapper module.**
A module interface that includes the existing headers in its global module fragment and exports entry points that are not templates.
The headers stay as they are, for the transclusions and for anyone who wants other capacities.
An importer neither parses nor instantiates the pipeline, at compile time or at run time.

The module's files would be a new unit under `src/smd/cl/`, its `CMakeLists.txt`, and the tests that would import it.

## Why it is not done

The module form has not been tried through CMake.
The compiled entry point has one caller, and with one caller it moves the cost and does not remove it.

## Evidence

`g++-16 (GCC) 16.2.1 20261101` on `main` at `6368d37`.
Wall time and peak memory are from `/usr/bin/time`; phases are from `-ftime-report`.

**Where a unit's time goes now.**

| Unit | Flags | Wall, peak | Optimise and emit | Constant evaluation | Template instantiation |
| --- | --- | --- | --- | --- | --- |
| a probe that checks `1` | `-fsyntax-only` | 7.2 s, 1.2 GB | | 0.76 s | 4.02 s |
| `eval/machine.test.cpp` | Debug | 70.8 s, 4.1 GB | 12.13 s | 43.75 s | 5.02 s |
| `eval/machine.test.cpp` | Asan | 187.8 s, 3.6 GB | 114.58 s | 51.34 s | 5.27 s |
| `conformance/corpus.test.cpp` | `-fsyntax-only` | 9.4 s, 1.2 GB | | 0.72 s | 5.40 s |

The corpus test evaluates almost nothing at compile time, and the last build recorded in `.build/build-gcc-16/.ninja_log` took 122 s over it at Asan, so nearly all of that is optimising and emitting the pipeline.
The same log has six `cl` test objects over 100 s at Asan: `machine`, `corpus`, `elaborate`, `machine_sender`, `read` and `driver`.

**The experiment.**
One interface unit, with the headers from `src` and overlay copies of three kit headers, `functor.hpp`, `monad.hpp` and `traversable.hpp`, that took the lambdas out of four `requires`-clauses, as the tree has since done:

```cpp
module;
#include <smd/cl/conformance/driver.hpp>
export module cl_image;

export namespace cl_image {
using report = smd::cl::conformance::program_report;

constexpr auto evaluate(std::string_view source) -> report {
    return smd::cl::conformance::evaluate_program(source);
}
constexpr auto ok(report const &r) -> bool { return r.how.is_value(); }

// Not inline: emitted once, in this unit's object file.
auto run(report const &image, std::string_view source) -> report;
} // namespace cl_image
```

The whole of it, with `resume` and the two images, is in [BL-0019](BL-0019-lisp-images-at-run-time.md).
An importer is `import cl_image;` and a `static_assert`, or a `main` that calls `run`.

| | Headers | Importing the module |
| --- | --- | --- |
| Check `1` | 6.8 s, 1.14 GB | 1.6 s, 0.56 GB |
| Check the four-form factorial of [BL-0016](BL-0016-standard-name-lookup.md) | 8.9 s, 1.58 GB | 3.7 s, 1.0 GB |

| Building the interface | Wall, peak |
| --- | --- |
| No optimisation | 20.9 s, 1.17 GB |
| `-O2` | 26.7 s, 1.16 GB |
| The Asan flags | 100.0 s, 2.58 GB |

The compiled module file is 63 MB.
At the Asan flags, a `main` that imports the module and calls `run` compiles in 11.6 s and 0.99 GB, and at `-O2` in 3.8 s.
That importer is five lines and has no Catch2 in it, so it is a floor for a test unit and not an estimate of one.
`import std` worked: `bits/std.cc` builds in 3.5 s.

**What the compiled entry point changed.**
On `main` at `b57200c` with pull requests #122 to #125 merged in.
The three compiles of each configuration ran concurrently, so under the same load:

| Unit | Flags | Before: wall, peak, object | After: wall, peak, object |
| --- | --- | --- | --- |
| `conformance/corpus.test.cpp` | Asan | 166.0 s, 3.75 GB, 110 MB | 47.1 s, 2.15 GB, 25 MB |
| `conformance/corpus.test.cpp` | Debug | 45.6 s, 2.02 GB, 91 MB | 24.1 s, 1.63 GB, 20 MB |
| `conformance/compiled_driver.cpp` | Asan | | 132.8 s, 2.93 GB, 90 MB |
| `conformance/compiled_driver.cpp` | Debug | | 32.7 s, 1.77 GB, 77 MB |

The corpus test is 119 s shorter at Asan and the new unit is 133 s, so the two together take 180 s where the one took 166 s.
The peak memory of any one compile falls, from 3.75 GB to 2.93 GB.
The time comes back when a second unit runs programs at the default capacities at run time.

`conformance/driver.test.cpp` was tried as that unit.
With its calls at the default capacities moved to `evaluate_or_run_program` it went from 406 s to 382 s at Asan, compiled concurrently, which is too small a difference to tell from the variation in these timings, and the change was not kept.
It runs programs under several other sets of limits, and `eval::limits` is a template argument of the machine, so each set is a machine of its own that the unit still compiles.

What the module leaves alone is constant evaluation: the four-form check still spends about two and a half seconds evaluating, which is [BL-0016](BL-0016-standard-name-lookup.md)'s to reduce.

## Open questions

- Does CMake 4.4.5 with Ninja scan and build this for GCC 16 without trouble, in the multi-config build the `Makefile` drives? Not tried.
- Does a unit that imports the module and then includes Catch2 compile? Not tried.
- Do `make compile-headers`, the MrDocs run and the `clang-23` toolchain still pass with a module unit in the tree? Not tried.
- Which units run programs at run time at the default capacities, and could call the compiled entry point? `eval/machine.test.cpp` builds its own chain from the installer, the reader, the elaborator and the machine, and does not go through the driver.
- Can the limits that `driver.test.cpp` varies become run-time values of the machine, so that one compiled machine serves them all?
- `docs/verification-matrix.md` argues that Debug and Asan witness different defects. Does a pipeline compiled once in each configuration witness what the same code compiled in each test unit did?
- Does a 63 MB module file, rebuilt whenever any `cl` header changes, cost more over a day's edits than it saves?

## Cost and risk

The module is medium, and most of its risk is in the build and not in the code: a first module in a tree whose root `CMakeLists.txt` turns modules off for the vendored libraries.
It wants `make test-matrix` and `make testinstall`.

## Decision criteria

Move a unit to the compiled entry point when it runs programs at run time at the default capacities.
Schedule the module when a second consumer wants the pipeline without its headers, which [BL-0019](BL-0019-lisp-images-at-run-time.md) would be.
Decline the module if the CMake questions above come back badly, and keep the entry point.
