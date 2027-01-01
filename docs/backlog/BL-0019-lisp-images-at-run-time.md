# BL-0019: a program is compiled and run in one constant evaluation

- **Status:** open — the lane is admitted in `docs/cl-language-plan.md` § 4 and its first step is in: a function in an image built by the compiler is called at run time; storage that grows and reclaims nothing is next; the owner's direction, 2026-12-31
- **Date:** 2026-12-30
- **Origin:** a survey of what compiling and running a program costs, asked for on 2026-12-30 alongside the language spine. The question was whether linking and running could be deferred to run time, and not only done in constant evaluation.
- **Frozen-tree impact:** none.

## What

`conformance::evaluate_program` installs the builtins, then reads, expands, elaborates and runs every form, in one call.
There is no way to stop after some forms and go on later, in another translation unit or at run time.

The finished `program_report` already holds everything such a stop would need: the symbol table, the core tree and the heap, with handles that are indices and survive a copy.
Call that an image.
The work is to make three things of it:

**Resume.**
A driver entry that takes an image and more source, and continues.
The standard library is then an image built once, and a Lisp unit that defines functions is an image built on it.

**Run later.**
An image built in constant evaluation and continued at run time, by the same machine compiled as ordinary code.

**Link.**
Two images built apart, on the same base, combined.
Their symbol tables have to be merged, and every symbol id in the second one's core tree and heap renumbered.

Run later comes first, and its first step is done.
`conformance::call_function` calls a function by name in an image and returns the image as the call leaves it.
The program is read, expanded, elaborated and run in one place, which may be a constant evaluation, and the call needs only the machine.
`conformance::run_function` is that call at the default capacities in the compiled driver of [BL-0018](BL-0018-compile-the-pipeline-once.md), so an executable that calls into a `constexpr` image compiles none of the pipeline.
The arguments of a call are values that need no storage, such as fixnums; a list or a string has to be made in the image first, and nothing does that yet.
The report now carries how many activations its run numbered, and a call goes on from that count.
Without it a closure kept in the image, which had captured a block that exited while the image was built, exited from a live block of the same number in the later call; in one run the same program is the error "target has already exited".
Resume has to carry the count in the same way.

Next, the run-time machine gets storage that grows, behind the heap interface it has now, and reclaims nothing.

The files are `src/smd/cl/conformance/driver.hpp` for resume, `src/smd/cl/conformance/image.hpp` and the compiled driver for running later, and `src/smd/cl/eval/heap.hpp` for the storage.
Linking is new.

## Why it is not done

Resume was tried on the day this was written and works, but as an experiment outside the tree.
What resuming and linking mean for the language is not decided: `docs/cl-language-plan.md` records that this evaluator's order is a source evaluator's and that `compile-file` and `eval-when` are not implemented.
The storage that grows is not written.
Linking has not been tried at all.

## Evidence

`g++-16 (GCC) 16.2.1 20261101` on `main` at `6368d37`, in the module of [BL-0018](BL-0018-compile-the-pipeline-once.md), which needs [BL-0017](BL-0017-lambdas-in-requires-clauses.md)'s change.

**Resume needs nothing the machine lacks.**
It was written against the existing interface, because `machine::store()` returns the heap by reference:

```cpp
constexpr auto resume(report const &base, std::string_view source) -> report {
    namespace cl = smd::cl;
    using table_type =
        cl::eval::symbol_table<cl::conformance::default_max_symbols,
                               cl::conformance::default_max_name_chars>;
    using program_type =
        cl::core::core_tree<cl::conformance::default_core_nodes,
                            cl::conformance::default_core_children>;
    report next = base;
    cl::eval::machine<cl::conformance::default_limits, program_type,
                      table_type>
        running{next.program, next.symbols, next.known};
    running.store() = next.store;
    next.how = cl::conformance::detail::read_and_run_all<
        cl::conformance::default_datum_nodes,
        cl::conformance::default_datum_list>(source, next.symbols,
                                             next.program, running,
                                             next.known);
    next.store = running.store();
    return next;
}

// The standard library, installed once when the interface is compiled.
inline constexpr report base = evaluate("NIL");

// A Lisp unit compiled once: importers get the finished image.
inline constexpr report prelude = resume(
    base, "(defun fact (n) (if (< n 2) 1 (* n (fact (- n 1)))))");

auto cl_image::run(report const &image, std::string_view source) -> report {
    return resume(image, source);
}
```

**At compile time.**
An importer asserting that `resume(prelude, "(fact 10)")` is 3628800 compiles in 1.65 s and 0.58 GB.
With three calls of `(fact 10)` it takes 3.26 s, where the same four forms from nothing take 3.69 s through the module and 8.87 s through the headers.
The two images, `resume` and `run` added 0.2 MB to a 63 MB module file.

**At run time.**
A `main` that calls `run(prelude, "(fact 10)")` prints 3628800, built at `-O2` and at the Asan flags.
The object file of that `main` is 759 KB at `-O2`, most of it the one image it names, which is [BL-0020](BL-0020-core-node-size.md)'s subject.

**The heap is the first limit.**
`(defun fib (n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2))))) (fib 12)` fails with "heap is full" at run time, through the module and through the headers alike.
`eval::limits` gives a program 1024 cells, a lexical environment is cons cells in that heap (`src/smd/cl/eval/environment.hpp`), and nothing is reclaimed.
That is a fair bound for a test and a poor one for a program meant to run.

## Open questions

- Which forms run when the image is built and which when it is loaded? This is `compile-file` and `eval-when`, and a macro's expander has to run at build time whatever the answer.
- Is resume a member of the driver, replacing `evaluate_program`'s body, or a second entry beside it?
- How does a caller pass a list or a string to a function in an image?
- Decision D14 keeps capacity out of the value types, so storage that grows should be a change of storage and nothing else. Is it? Not tried.
- When the run-time machine comes to reclaim environments, how does it, given that a closure may hold one?
- Does resuming have to copy the whole image? A copy is cheap in operations (zero-initialising the core tree costs 65,024), and it is half a megabyte at run time.
- Is linking wanted at all, or is a chain of images, each resumed from the last, enough?
- Does the sender backend (`src/smd/cl/sender/`) run an image, or only a machine it was handed?

## Cost and risk

Resume is small, and the experiment is most of it.
Running later costs what [BL-0018](BL-0018-compile-the-pipeline-once.md) costs.
The storage policy and the semantics are design work of the size of a spine step, and linking is larger than either.

## Decision criteria

This is a lane in the sense of `docs/cl-language-plan.md` § 4, "Later lanes and their admission criteria", and it is admitted there.
The owner has chosen its first target and its storage, and it lands through a feature branch of stacked pull requests.
The storage step is next.
Resume alone is worth taking earlier only if something wants the installed library as an image.
That saves a program the install, which is 0.55M operations of the 8.7M the smallest program costs ([BL-0016](BL-0016-standard-name-lookup.md)), so it is not a reason by itself.
