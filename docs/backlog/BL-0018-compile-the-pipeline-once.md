# BL-0018: every test unit instantiates and compiles the whole pipeline

- **Status:** open — the compiled entry point is tried first and the module later; the owner's direction, 2026-12-31
- **Date:** 2026-12-30
- **Origin:** a survey of what compiling and running a program costs, asked for on 2026-12-30 alongside the language spine. The question was whether C++ modules could separate the compilation.
- **Frozen-tree impact:** none.

## What

`cl` is header-only, and the pipeline is templates over its capacities.
So every unit that evaluates a program parses the headers, instantiates the reader, expander, elaborator and machine, and, if it also runs a program at run time, optimises and emits all of them.

Compile the pipeline once for the default capacities, and let a unit that wants only those call it.
Two forms, the compiled entry point first and the module after it:

**A compiled entry point.**
A function that is not a template and not inline, defined in one `.cpp`, that reads and runs a source string with the default capacities.
A test that checks a program at run time calls it and emits none of the pipeline.

**A wrapper module.**
A module interface that includes the existing headers in its global module fragment and exports entry points that are not templates.
The headers stay as they are, for the transclusions and for anyone who wants other capacities.
An importer neither parses nor instantiates the pipeline, at compile time or at run time.

The files are a new unit under `src/smd/cl/`, its `CMakeLists.txt`, and the tests that would call it.

## Why it is not done

It was measured on the day this was written, outside the build.
The module form needs [BL-0017](BL-0017-lambdas-in-requires-clauses.md) first, and has not been tried through CMake.
The compiled form changes `cl` from interface libraries to one with an object in it, which reaches `make install` and [BL-0005](BL-0005-export-live-trees-and-turn-testinstall-green.md).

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
One interface unit, with the headers from `src` and overlay copies of the three kit headers of [BL-0017](BL-0017-lambdas-in-requires-clauses.md):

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

What the module leaves alone is constant evaluation: the four-form check still spends about two and a half seconds evaluating, which is [BL-0016](BL-0016-standard-name-lookup.md)'s to reduce.

## Open questions

- Does CMake 4.4.5 with Ninja scan and build this for GCC 16 without trouble, in the multi-config build the `Makefile` drives? Not tried.
- Does a unit that imports the module and then includes Catch2 compile? Not tried.
- Do `make compile-headers`, the MrDocs run and the `clang-23` toolchain still pass with a module unit in the tree? Not tried.
- How many tests use capacities other than the defaults? Those still instantiate their own pipeline, and `eval::limits` is a template argument, so each set of limits is its own instantiation.
- `docs/verification-matrix.md` argues that Debug and Asan witness different defects. Does a pipeline compiled once in each configuration witness what the same code compiled in each test unit did?
- Does a 63 MB module file, rebuilt whenever any `cl` header changes, cost more over a day's edits than it saves?

## Cost and risk

The compiled entry point is small: one `.cpp`, one target, and the tests that choose to call it.
The module is medium, and most of its risk is in the build and not in the code: a first module in a tree whose root `CMakeLists.txt` turns modules off for the vendored libraries.
Either wants `make test-matrix` and `make testinstall`.

## Decision criteria

The compiled entry point is tried first, as a pull request of its own into `main`; the six units above are where the time goes.
Schedule the module when a second consumer wants the pipeline without its headers, which [BL-0019](BL-0019-lisp-images-at-run-time.md) would be.
Decline the module if the CMake questions above come back badly, and keep the entry point.
