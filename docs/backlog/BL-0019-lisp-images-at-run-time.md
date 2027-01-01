# BL-0019: a program is compiled and run in one constant evaluation

- **Status:** open — the lane is admitted in `docs/cl-language-plan.md` § 4 and three steps are in: a function in an image built by the compiler is called at run time, the image can be given storage that grows and reclaims nothing, and a call can be made in the image itself, which is how a string or a list is passed to one; resume and linking are open; the owner's direction, 2026-12-31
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
The report now carries how many activations its run numbered, and a call goes on from that count.
Without it a closure kept in the image, which had captured a block that exited while the image was built, exited from a live block of the same number in the later call; in one run the same program is the error "target has already exited".
Resume has to carry the count in the same way.

The storage that grows is in too.
`eval::basic_heap` keeps its objects in pools that are a policy: `fixed_pools` are the `static_vector`s the heap had, and `growing_pools` are `kit::foundation::segmented_vector`s, which allocate in blocks and never move an element.
`eval::limits` has a `grows` field, and a machine whose limits grow has a growing heap and a growing stack of frames, and no budget of steps to speak of.
`conformance::with_growing_storage` copies an image into a report with such limits, each object under the handle it had, and `grow` and `run_function` in `compiled_image.hpp` are that and the call, compiled once.
Nothing is reclaimed, so a call is bounded by memory.
The symbol table and the core tree keep their capacities, because a call interns little and elaborates nothing.

The third step is a call in the image itself.
`conformance::call_function_in_place` takes the image by reference and returns how the call completed.
A heap that grows is moved into the machine and back, where `call_function` copied it three times, so a call into a grown image costs what the call does and not what the image holds.
A fixed heap is arrays, and is copied each way.
`call_function` is now a copy of the image and a call in place.
An argument that needs storage is made in the image's heap before the call, with the heap's own `make_string` and `cons`, and a result that has storage is read from it afterwards with `string` and `list`.
The call leaves the image's own completion alone, so an image can still be called after a call into it failed: what the failed call assigned is still assigned, and a special variable it had bound is as it was before.
`run_function_in_place` is that call compiled once, for a fixed image in `compiled_driver.hpp` and a grown one in `compiled_image.hpp`.
A machine whose continuation grows allocates sixteen frames first, and not the 1,024 a `segmented_vector` allocates by default, because a machine is made for each call and a block is cleared when it is allocated.

The files are `src/smd/cl/conformance/driver.hpp` for resume, `src/smd/cl/conformance/image.hpp`, the compiled driver and `compiled_image.hpp` for running later, and `src/smd/cl/eval/heap.hpp` and `src/smd/kit/foundation/segmented_vector.hpp` for the storage.
Linking is new.

## Why it is not done

Resume was tried on the day this was written and works, but as an experiment outside the tree.
What resuming and linking mean for the language is not decided: `docs/cl-language-plan.md` records that this evaluator's order is a source evaluator's and that `compile-file` and `eval-when` are not implemented.
Linking has not been tried at all.

## Evidence

`g++-16 (GCC) 16.2.1 20261101` on `main` at `6368d37`, in the module of [BL-0018](BL-0018-compile-the-pipeline-once.md), with the lambdas taken out of four `requires`-clauses in `kit/foundation`, as the tree has since done.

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

**With storage that grows.**
On the stack's branch, a `constexpr` image that defines `fib` and a function that recurses to the depth of its argument was copied with `with_growing_storage` and called at run time, built at `-O1`.
`(fib 25)` is 75025 and a recursion 100,000 deep returns, together in 0.76 s and 244 MB, where the image itself reports "heap is full" and "control stack overflow" for both.
The same calls at smaller sizes run clean under the address and undefined-behaviour sanitizers.
The 244 MB is what nothing reclaimed costs: every environment a call made is still there when it returns.

**A call in place.**
On the stack's branch at `-O2`, a grown image that had run `(fib n)` was then called a thousand times with a function that adds its argument to a special variable.

| Before the calls | A thousand calls in place | A thousand calls through `call_function` |
| --- | --- | --- |
| `(fib 15)` | 83 ms | 530 ms |
| `(fib 20)` | 88 ms | 1,142 ms |
| `(fib 25)` | 71 ms | 6,660 ms |

These are single runs on a loaded machine.
`call_function` is as this step leaves it, with one copy of the image for each call; as it was, with three copies of the heap, it was not timed.
A call in a copy costs more the more the image holds, and a call in place does not.
What a call in place cost in that table was not the addition.
Under callgrind, `memset` was 71% of the instructions of two thousand such calls, and 69% were in 2,050,048 calls of it from one function.
That is 1,024 for each of the 2,002 calls the profile made, which are the two thousand, the one that ran `(fib 15)` before them and one that read the sum after: the first block of the continuation of a machine that is made for each call, cleared a frame at a time.

**With a first block of sixteen frames.**
The same image and the same calls, with the two builds run one after the other:

| Calls after `(fib 20)` | First block of 1,024 frames | First block of 16 frames |
| --- | --- | --- |
| A thousand, in place | 80 ms | 4.6 ms |
| 200,000, in place | 8.6 s | 0.68 s |

At 200,000 calls that is about 43 µs a call before and 3.4 µs after.
`(fib 27)` alone, which is many calls inside one machine, took 0.72 s before and 0.74 s after.
These too are single runs on a loaded machine.

## Open questions

- Which forms run when the image is built and which when it is loaded? This is `compile-file` and `eval-when`, and a macro's expander has to run at build time whatever the answer.
- Is resume a member of the driver, replacing `evaluate_program`'s body, or a second entry beside it?
- A caller makes an argument with the heap's own members, one `cons` at a time for a list. Does an image want an interface of its own for that: a list from a range, a symbol by name, a result printed as text?
- Decision D14 keeps capacity out of the value types, so storage that grows should be a change of storage and nothing else. It was: no value type, builtin or machine step changed, only what the heap and the frame stack are made of.
- A bignum is interned by searching the digit pool, and a ratio by searching the ratios, so making many of either is quadratic. That was bounded by the pools' capacities and is not now.
- A growing machine has no budget of steps, so a program that does not end does not end. Does a run-time call want a budget the caller sets?
- When the run-time machine comes to reclaim environments, how does it, given that a closure may hold one? Until it does, a long-running program holds everything it ever bound.
- Does resuming have to copy the whole image? A copy is cheap in operations (zero-initialising the core tree costs 65,024), and it is half a megabyte at run time.
- A call in place moves a growing heap and copies a fixed one, twice, because moving a `static_vector` is copying it. Should the machine borrow the image's heap and not own one?
- A call in place still makes a machine for itself and allocates its first frames. At 3 to 5 µs a call, is there a program that wants one machine kept between calls?
- A call that fails in place leaves what it had allocated and assigned. Is that what a caller wants, or does it want the image as it was before the call, which costs the copy `call_function` makes?
- Is linking wanted at all, or is a chain of images, each resumed from the last, enough?
- Does the sender backend (`src/smd/cl/sender/`) run an image, or only a machine it was handed?

## Cost and risk

Resume is small, and the experiment is most of it.
Running later costs what [BL-0018](BL-0018-compile-the-pipeline-once.md) costs.
The storage policy and the semantics are design work of the size of a spine step, and linking is larger than either.

## Decision criteria

This is a lane in the sense of `docs/cl-language-plan.md` § 4, "Later lanes and their admission criteria", and it is admitted there.
The owner has chosen its first target and its storage, and it lands through a feature branch of stacked pull requests.
A program that runs for long needs its storage reclaimed next: the 244 MB above is what one call left.
Resume alone is worth taking earlier only if something wants the installed library as an image.
That saves a program the install, which is 0.55M operations of the 8.7M the smallest program costs ([BL-0016](BL-0016-standard-name-lookup.md)), so it is not a reason by itself.
