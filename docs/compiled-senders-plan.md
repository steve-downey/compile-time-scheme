# Compiling Common Lisp to senders during constant evaluation

- **Status:** the exploration was started on 2026-12-30. The application is proposed and not ratified.
- **Date:** 2026-12-30
- **Baseline:** `3ebb477`, after the float functions.
- **Supersedes nothing yet.** If ratified it reverses one line of [the language plan](cl-language-plan.md#1-starting-point) and reopens [DIV-0015](divergences/DIV-0015-sender-backend-has-no-constexpr-twin.md); see [what ratifying changes](#what-ratifying-changes).

The idea is to treat senders and receivers as a continuation-passing form and to compile a Common Lisp source string to that form while the C++ compiler is evaluating constants.
The result of compiling a program is a C++ type that models `sender`.
No datum tree, core tree or frame stack exists in the object file, and nothing translates a tree to senders at runtime.

This document has two parts.
[The exploration](#exploration) is a set of small builds that each answer a named question.
[The application](#application) is the plan for the real compiler, and every stage of it depends on an answer from the exploration.

Questions, stages and decisions are named by slug.
A stage's ordinal is reading order only.

## The correspondence

| Continuation-passing | Senders and receivers | `eval::machine` today |
| --- | --- | --- |
| A term waiting for its continuation | sender | a core node in `control_` |
| The continuation | receiver | a frame, `detail::k_*` |
| Applying a term to its continuation | `connect` | pushing a frame on `konts_` |
| The continuation's closure record | operation state | the frame's fields |
| Running | `start` | `step` |
| Return, error, nonlocal exit | `set_value`, `set_error`, `set_stopped` | the three channels of `eval::outcome` (D13) |
| The dynamic context | the receiver's environment | the machine's registers and heap |

`eval::machine` is the defunctionalised form of the right-hand column: its frames are a closed variant of continuations, and `resume_visitor` is their one `apply` function.
Compiling to senders goes the other way.
Each core tag becomes a sender type, each frame kind becomes a receiver type, and the C++ compiler does the closure conversion when it instantiates `connect`.

That makes `machine.hpp` the specification for the new backend.
`branch_visitor` says what each sender's `start` does, and `resume_visitor` says what each receiver's `set_value` does.

## What the probes established

Four throwaway probes were run on 2026-12-30 with `g++-16` (16.2.1 20261101) and `g++-17` (17.0.0 20261205) against the vendored Beman Execution.
They are evidence for the plan, not code to keep.

**The value-to-type bridge works.**
An ordinary constexpr parser built a tree from a string, and a consteval function folded the tree into a `std::meta::info` with `substitute` and `reflect_constant`.
Splicing that reflection gave a sender type, and `sync_wait` ran it.

```cpp
consteval auto compile(tree const &t, int id) -> std::meta::info {
    node const &n = t.nodes[static_cast<std::size_t>(id)];
    if (n.op == 'n')
        return substitute(^^lit, {std::meta::reflect_constant(n.value)});
    if (n.op == 'x')
        return ^^var;
    return substitute(^^binop, {std::meta::reflect_constant(n.op),
                                compile(t, n.lhs), compile(t, n.rhs)});
}
using program = [:compile("(+ (* x x) (- 10 3))"):];
// program is binop<'+', binop<'*', var, var>, binop<'-', lit<10>, lit<3>>>
```

Both compilers accept it with `-std=c++26 -freflection`.
`etc/gcc-flags.cmake` does not pass `-freflection` yet.
`TOOLCHAIN=gcc-17` already exists as `etc/gcc-17-toolchain.cmake`.

**Beman's customisation points are still not constant-evaluable.**
`connect`, `set_value` and `just` are all non-`constexpr` in the vendored tree, so DIV-0015 holds for any program built from Beman's own algorithms.

**Hand-written sender types can run in a `static_assert` and still compose with Beman at runtime.**
The types need constexpr member `connect` and `start`, and they complete their receiver through a small shim that calls the member when it is accessible and the customisation point otherwise.

```cpp
template <class R> constexpr auto complete(R &&r, int v) noexcept -> void {
    if constexpr (requires { std::forward<R>(r).set_value(v); }) {
        std::forward<R>(r).set_value(v);
    } else {
        ex::set_value(std::forward<R>(r), v);
    }
}
```

With that, `static_assert(run(add<add<lit<1>, lit<2>>, lit<39>>{}) == 42)` passes, and the same types run under `sync_wait(when_all(..., ... | then(f)))`.
Beman at this revision finds completion signatures through a static consteval `get_completion_signatures`, which the hand-written types must provide.

**Synchronous completion grows the C++ stack unless the calls are forced to be tail calls.**
A five-million-iteration loop written as `start` calling `set_value` calling `start` gave these results on `g++-16`:

| Flags | plain `return` | `[[gnu::musttail]] return` |
| --- | --- | --- |
| `-O0` | segmentation fault | completes |
| `-O0 -fsanitize=address,undefined` | stack overflow reported | completes |
| `-O3 -fsanitize=address,undefined` | completes | completes |

The `Debug` half of `make test-matrix` is `-O0`, so the optimiser cannot be relied on.
`[[gnu::musttail]]` is a candidate answer and the probe was too small to show its limits.

**A reading note on `substitute`.**
Barry Revzin's "Behold the power of meta::substitute" shows that a regular consteval function can be the engine of a compile-time translator.
`substitute` turns values into constants, and `extract` pulls a function pointer of a known signature back out of a substituted function template.
The post credits Ben Deane with showing that reflection forms a monad.
Deane's post and the linked talk were not read for this plan, so no unit or bind is asserted here.
Two consequences are taken up below: the generator can be a fold whose carrier is `info`, under [value-to-type-bridge](#value-to-type-bridge), and `extract` can produce a per-function entry pointer without the caller naming the callee's type, under [calls-and-recursion](#calls-and-recursion).

## Why the current core does not fit as it stands

The front of the pipeline fits.
The reader, the macro expander and the elaborator are already constexpr, and `core::core_tree` is a usable input to a consteval generator.

The evaluator does not, in five places.

1. **Names are resolved at runtime.**
   The lexical environment is a heap association list searched by `symbol_id`.
   A compiled program should resolve every lexical reference to a slot during constant evaluation.
2. **The continuation is searched as data.**
   `throw`, handler lookup and restart lookup walk `konts_`.
   A compiled continuation is a chain of receivers with no common type to walk, so each of these needs its own runtime register.
3. **Builtins re-enter the machine.**
   `k_walk`, `k_sort`, `k_set`, `k_subst`, `k_match` and `k_equal` are frames because `mapcar`, `sort` and their relatives call Lisp functions.
   Those builtins have no meaning outside the machine.
4. **Pure builtins are machine members.**
   `apply_text`, `apply_print`, `coerce` and many others are member functions of `machine` in a 4700-line header.
   A second backend can share them only once they are free functions over a heap.
5. **Budgets are part of the semantics.**
   `limits::frames` and `limits::steps` turn runaway programs into diagnosed errors.
   A compiled program has no step counter unless one is compiled in.

One thing forces the machine to stay regardless.
A macro function runs while the program is being compiled, between reading and elaboration.
A consteval function cannot splice a type and then run it in the same evaluation, so the compiled backend cannot expand its own macros.
The machine remains the macro-time evaluator, and that makes it available as a differential oracle at no extra cost.

## Open questions

Each question is answered by one or more exploration stages and graduates in place when it is.
The exception is [higher-order-builtins](#higher-order-builtins), which no exploration stage answers and which is decided when the application reaches it.

### value-to-type-bridge

**Question.** How does a constexpr tree become a C++ type?
**Status.** Partly answered: reflection works on both compilers.
**Candidates.** A consteval fold returning `std::meta::info`, or templates indexed by node number over a static tree.
**Leaning.** The fold.
It is an ordinary function, so it can be a recursion scheme over `tagged_tree` with an algebra whose carrier is `info`, which is the shape `AGENTS.md` already asks traversals to have.
**Still open.** How literals reach runtime (`reflect_constant`, `define_static_string`, `define_static_array`), whether the existing schemes are usable with a consteval-only carrier, and whether transient `std::vector` can replace fixed arenas inside the generator.

### instruction-set

**Question.** Are the senders Beman's algorithms or types this project writes?
**Status.** Partly answered: only hand-written types can have a constexpr twin.
**Leaning.** Hand-written sender types as the instruction set, modelling `sender` so that Beman is used at the boundary for `sync_wait`, `when_all` and schedulers.
**Still open.** How many distinct sender types the core needs, and whether `let_value` and `then` can be used anywhere inside a program without losing the twin.

### compile-errors

**Question.** What does an ill-formed Lisp program compile to?
**Status.** OPEN.
**Candidates.** A C++ diagnostic, or a sender that completes with the elaboration error.
The conformance corpus expects malformed programs to complete on the error channel, so the second is needed at least as a mode.

### value-representation

**Question.** What do completions carry, and where does the heap live?
**Status.** OPEN.
**Leaning.** `set_value_t(eval::value)` first, with the heap, function slots and dynamic state in a runtime context reached through the receiver's environment.
Typed completion signatures for fixnum-only code are an optimisation to try after the semantics work.
Multiple values need a choice between a variadic signature, `eval::multiple_values`, and a values register in the context.

### lexical-environment

**Question.** Where do variables live once names are resolved at compile time?
**Status.** OPEN.
**Candidates.** Heap frames addressed by depth and index, or slots inside operation states with boxes for captured and assigned variables.
A closure can outlive the operation state that bound its variables, so the second needs escape analysis.

### calls-and-recursion

**Question.** How is a function called without the callee's operation state appearing in the caller's type?
**Status.** OPEN.
A recursive function's operation state contains itself if it is nested inline, so every call needs an indirection.
**Candidates.** A type-erased activation frame allocated per call and a type-erased return receiver; a closed-world dispatch that switches over the program's finite set of lambdas; an entry function pointer per lambda obtained with `extract`.
The function slot of a `defun` name is resolved at call time, so a named call is dynamic unless the compiler proves the name is never redefined.

### stack-depth

**Question.** Does a loop or a tail call run in bounded C++ stack at `-O0`?
**Status.** OPEN, and the gate for the whole idea.
**Candidates.** `[[gnu::musttail]]` on every completion, or a trampoline that bounces at call boundaries, which in sender terms is a scheduler.
**Still open.** Whether `musttail` survives real receivers with destructors and differing signatures, what the trampoline costs per call, and how the constexpr twin behaves against `-fconstexpr-depth` and `-fconstexpr-ops-limit`.

### control-channels

**Question.** How do `block`, `tagbody`, `catch`, `unwind-protect` and the condition system map onto three completion channels?
**Status.** OPEN.
A `return-from` whose block is lexically visible in the same function can complete the block's receiver directly, which is what the continuation-passing form is for.
An exit that crosses a function boundary needs `set_stopped` with the target and payload in the context, as the `smdlisp` backend did.
`handler-bind` runs its handler without unwinding, so it needs a handler stack in the context and no channel at all.

### higher-order-builtins

**Question.** What replaces the machine frames behind `mapcar`, `sort` and the keyed sequence functions?
**Status.** OPEN.
**Candidates.** A Lisp prelude compiled with each program that uses it, or hand-written sender algorithms.

### compile-time-cost

**Question.** What does compiling a program this way cost in time, memory, symbol length and object size?
**Status.** OPEN.
The operation state's type names its whole continuation, so nesting may grow faster than program size.
The budget is set from a baseline measured before the first stage.

### program-interface

**Question.** What does the user write, and how does a compiled program meet host senders?
**Status.** OPEN.
The payoff that a closure compiler would not give is a Lisp primitive that is a host sender and completes later on another scheduler.
That raises heap ownership, because one program's heap has one owner.

## Exploration

The exploration lives on a feature branch in its own worktree.
The branch is `compiled-senders`, and each stage is a pull request into it, stacked on the stage before.
During the exploration `-freflection` is a compile option on the playground's own targets.
Making it a flag for the whole build is a decision for the application.

From stage 2 on, the input is the real `core::core_tree`, restricted to the tags a stage supports.
That keeps the reader and elaborator as the way tests are written, and it lets any corpus program whose tags are all supported run on both backends from the first day.

Every stage asserts its results in a `static_assert` and in a runtime test, and passes `make test-matrix` on `gcc-16` and `gcc-17`.
Every stage records compile time, peak compiler memory and object size for its tests.

The stages, in reading order:

1. [reflected-sender-zero](#reflected-sender-zero)
2. [first-order-core](#first-order-core)
3. [calls-and-frames](#calls-and-frames)
4. [bounded-stack](#bounded-stack)
5. [exits-and-handlers](#exits-and-handlers)
6. [host-senders](#host-senders)
7. [cost-at-scale](#cost-at-scale)

### reflected-sender-zero

**Answers.** [value-to-type-bridge](#value-to-type-bridge).
**Build.** The first probe as a tested component, with the toy expression language it already has.
**Exit.** The program type is an empty class, and the test binary contains no symbol from the tree or the parser.

### first-order-core

**Answers.** [instruction-set](#instruction-set), [value-representation](#value-representation), [compile-errors](#compile-errors), and the first numbers for [compile-time-cost](#compile-time-cost).
**Build.** A generator from `core_tree` for literals, variables, `if`, `progn`, immediately applied lambdas, and calls to a handful of pure builtins, carrying `eval::value`.
Write the same subset once with Beman's `let_value` and `then` for comparison.
**Exit.** The supported corpus entries agree with the machine, and the comparison gives operation-state sizes, instantiation counts and compile times for both instruction sets.

### calls-and-frames

**Answers.** [calls-and-recursion](#calls-and-recursion), [lexical-environment](#lexical-environment).
**Build.** `defun`, recursion, closures and `funcall`, with one of the indirections chosen after trying at least the erased frame and the `extract` entry pointer.
**Exit.** Recursive and mutually recursive functions and an escaping counter closure agree with the machine.

### bounded-stack

**Answers.** [stack-depth](#stack-depth).
**Build.** A loop and a tail-recursive function run for ten million iterations under `Debug` and `Asan`, with `musttail` and with a trampoline.
**Exit.** One approach runs both in constant stack under both configurations, and its cost per call is measured.
**This is the gate.** If neither approach holds, the idea stops here or narrows to programs without unbounded loops, and that is the finding.

### exits-and-handlers

**Answers.** [control-channels](#control-channels).
**Build.** `block` and `return-from` as a direct completion, one exit through a closure, `unwind-protect`, `catch` and `throw`, and one `handler-bind` that declines.
**Exit.** Each agrees with the machine, including cleanup order.

### host-senders

**Answers.** [program-interface](#program-interface).
**Build.** A Lisp primitive backed by a host sender that completes on another thread, and `when_all` over two compiled programs.
**Exit.** A program suspends, resumes on the other scheduler and completes, with a written statement of who owns the heap while it is suspended.

### cost-at-scale

**Answers.** [compile-time-cost](#compile-time-cost).
**Build.** Generated programs of about one hundred, one thousand and five thousand core nodes, compiled and measured against the machine running the same programs.
**Exit.** A growth curve for each cost, and a statement of the largest program that stays inside the budget.

### Closing the exploration

The exploration closes with each question above graduated in place and one decision: proceed, proceed in a narrower shape, or stop.
The feature branch merges to `main` with that decision, whichever it is, because the playground and its measurements are worth keeping either way.

## Application

Every stage below is conditional, and the exploration may reorder or remove any of them.

The compiled backend is added beside the machine.
The machine stays as the macro-time evaluator and as the oracle.
The conformance driver gains a third observation: for every corpus program the compiled sender's completion equals the machine's.
A consteval predicate says whether a core tree uses only supported tags, so unsupported programs are counted, not skipped silently, and the count only goes down.

The stages, in reading order:

1. [leaf-builtin-extraction](#leaf-builtin-extraction)
2. [resolved-core](#resolved-core)
3. [runtime-context](#runtime-context)
4. [first-order-spine](#first-order-spine)
5. [functions-and-calls](#functions-and-calls)
6. [special-variables](#special-variables)
7. [nonlocal-control](#nonlocal-control)
8. [multiple-values](#multiple-values)
9. [conditions-and-restarts](#conditions-and-restarts)
10. [higher-order-library](#higher-order-library)
11. [program-surface](#program-surface)

### leaf-builtin-extraction

Move the pure builtins out of `machine` into free functions over a heap and an argument list.
This is true on its own and can land on `main` before anything else is decided.

### resolved-core

A constexpr pass from `core_tree` to a resolved form: lexical addresses, free variables, captured and assigned variables, a numbered table of the program's lambdas, tail positions, and pooled literals.
It is tested as a tree, with no senders involved.

### runtime-context

The heap, function slots, global and special values, the handler stack and the exit register as one object reached through the receiver's environment.
It reuses `eval::heap`, `eval::value` and the numeric, text and printer components unchanged.

### first-order-spine

Literals, quoted data, variables, assignment, `if`, `progn`, `let` and pure builtin calls.
The corpus ratchet starts here.

### functions-and-calls

`defun`, `lambda`, closures, `funcall`, `apply`, the full ordinary lambda list, activation frames and bounded-stack calls.

### special-variables

`defvar`, dynamic binding, and restoration on every channel.

### nonlocal-control

`block`, `tagbody`, `catch`, `throw` and `unwind-protect`.

### multiple-values

`values`, `multiple-value-call` and single-value contexts, which the `smdlisp` sender backend never covered.

### conditions-and-restarts

Signalling, handlers and restarts over the context's stacks.

### higher-order-library

The sequence functions that take functions, by whichever route [higher-order-builtins](#higher-order-builtins) chose.

### program-surface

The public spelling of a compiled program, host-sender primitives, an example, the install test, and a decision on whether `machine_sender` stays as the interpreted sender.

## What ratifying changes

- The language plan's starting-point table says of the sender backend, "Preserve the adapter rather than implementing the language twice."
  This plan implements the language twice on purpose, with the corpus holding the two together.
  That is a supersession and follows [DIV-0029](divergences/DIV-0029-superseding-a-ratified-decision.md).
- DIV-0015 is recorded as accepted-permanent.
  It stays true of `machine_sender` and of anything built from Beman's algorithms, and stops being true of the compiled backend if [instruction-set](#instruction-set) is answered as the probes suggest.
- [cps-direction.md](cps-direction.md) describes the first front end's closure compiler and is unaffected.
- A compiled program has no step or frame budget, so corpus entries that expect a budget diagnosis need a recorded divergence or a compiled-in counter.

## Decisions the exploration assumes

The exploration was started without a ruling on the first two, so they stay assumptions until one is given.

1. Whether the compiled backend sits beside the machine or is meant to replace it.
   The plan assumes beside, because macro expansion needs the machine in any case.
2. Whether the exploration uses the real core tree from its second stage.
   The plan assumes it does.
3. Whether the exploration is one feature branch closed by a single merge.
   Decided by the user on 2026-12-30: it is, with each stage a stacked pull request into the branch.
