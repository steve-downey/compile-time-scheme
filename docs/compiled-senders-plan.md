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
**Status.** Answered for a toy language by [reflected-sender-zero](#reflected-sender-zero): a consteval fold whose carrier is `std::meta::info`, on both compilers.
Literals that are not structural values, and the real core tree, are still open.
**Candidates.** A consteval fold returning `std::meta::info`, or templates indexed by node number over a static tree.
**Leaning.** The fold.
It is an ordinary function, so it can be a recursion scheme over `tagged_tree` with an algebra whose carrier is `info`, which is the shape `AGENTS.md` already asks traversals to have.
**Still open.** How literals reach runtime (`reflect_constant`, `define_static_string`, `define_static_array`), whether the existing schemes are usable with a consteval-only carrier, and whether transient `std::vector` can replace fixed arenas inside the generator.
**Log.**
2026-12-30: The playground package `src/smd/cps/` compiles a source string to a sender type with `compile_program`, on `g++-16` and `g++-17`.
The fold is the existing `cata` from `src/smd/cl/foundation/tagged_tree_schemes.hpp`, unmodified, with `std::meta::info` as its carrier and a consteval algebra.
The scheme is a `constexpr` function template, and calling a consteval algebra makes its instantiation an immediate function, so no consteval copy of the schemes is needed.
Integer literals and an enumeration reach the type through `reflect_constant`; strings and other non-structural literals were not tried.
A transient `std::vector` works inside the parser during constant evaluation, while the tree itself is still the fixed-capacity `tagged_tree`.
The program type is an empty class.
An executable that only runs a compiled program contains no symbol from the parser, the tree or the generator at `-O0` or at `-O3` with sanitizers, and its source text is not in the stripped binary either.
2026-12-31: [linear-encoding](#linear-encoding) tried the other candidate, templates indexed by position over a static plan.
The type of a compiled program is `linear_program<Tag, Chain, Host>`, and no `std::meta::info` is spliced to make it.
The only reflection facility it uses is `define_static_array`, which moves the steps from a transient `std::vector` into static storage; `template for` then expands them.
`substitute`, `reflect_constant`, `extract` and `define_aggregate` were not needed for a language whose results are all `int`.
The front end is now the part that meets a compiler limit: `-fconstexpr-ops-limit` applies to each constant expression, and parsing, placing and planning are three separate constexpr variables so that each has its own budget.

### instruction-set

**Question.** Are the senders Beman's algorithms or types this project writes?
**Status.** Partly answered: only hand-written types can have a constexpr twin.
**Leaning.** Hand-written sender types as the instruction set, modelling `sender` so that Beman is used at the boundary for `sync_wait`, `when_all` and schedulers.
**Still open.** How many distinct sender types the core needs, and whether `let_value` and `then` can be used anywhere inside a program without losing the twin.
Whether one program can run by the driver loop during constant evaluation and by tail calls through its receivers at runtime.
**Log.**
2026-12-30: The three toy instructions run in a `static_assert` through member `connect` and `start`, and the same types run under `sync_wait`, `when_all`, `then` and `write_env`.
The fallback to the customisation points is needed in practice, because the members of Beman's own receivers are private.
Beman's `sender_in` cannot be used to check an instruction: at the vendored revision it holds for every sender in every environment, because its `is_constant` concept ignores its argument.
Tests must name `completion_signatures_of_t`, or ask whether `sync_wait` accepts the sender.
2026-12-31: In [linear-encoding](#linear-encoding) a program is one sender type and one operation state, and its instructions are not senders.
The sender protocol is whole at the boundary of a program: `connect`, `start`, the completion signatures and the environment.
Inside, an instruction is an index into a plan, and a value goes from one instruction to the next through a slot in the frame.
A real sender can stand at any serious term: `just(v) | then(f)` is connected to a continuation receiver named by the program and an index, and its `set_value` resumes the program.
With direct or tail calls that receiver is the continuation of every serious term; with the driver loop it exists only where a host sender does, and a term performed inline stores its value and returns the next index.
2026-12-31, on review of [linear-encoding](#linear-encoding): the stage does not refute the idea, and it changes what "senders as the continuation-passing form" can mean.
Giving every term its own sender type is what made names and objects grow with the square of the program, so the terms inside a program cannot each be a sender type that the next one is connected to.
The receiver can be kept: with direct or tail calls every serious term completes through `set_value` on a receiver named by the program and an index, and that receiver is its continuation.
The driver loop gives that up for terms performed inline, and it also leaves a table of the instructions' addresses in the executable, which the other two ways do not need.
The loop is required only during constant evaluation, where `-fconstexpr-depth` counts a tail call.
At runtime the tail calls run in constant stack at `-O0`, and at `-O3` with sanitizers they cost 2 to 4 ns for each term, where the loop costs 7 to 8 ns at five hundred terms and 33 to 79 ns at five thousand.
So the candidate to try is one program that uses both, chosen by `if consteval`: the loop in a `static_assert` and tail calls through the receivers at runtime.
[bounded-stack](#bounded-stack) tries it.
Among the [decisions the exploration assumes](#decisions-the-exploration-assumes), the one on whether such a program still counts as compiled to senders records the reading this plan takes until a ruling is given.
2026-12-31: `let_value` cannot be used inside a program whose completions have no `exception_ptr`.
At the vendored revision it names `set_error` with an `exception_ptr` on its receiver even when nothing it calls can throw, so it does not compile with an erased receiver, and [erased-sender](#erased-sender) wrote a small sender in its place.
`just`, `then`, `schedule` and `when_all` had no such trouble.

### operation-state-naming

**Question.** How are operation states and receivers named so that names and object size grow linearly with the program?
**Status.** Answered for a toy language by [linear-encoding](#linear-encoding): a program tag and an instruction index, over one flat frame.
In the first encoding a child's operation state is `Child::state<Parent::state<Receiver>::lhs_receiver>`, so every state's type spells out its whole continuation and every sender beneath it.
**Candidates.** States and receivers named by a short program tag and a node index, with the continuation found by index and the storage in one flat frame for the body; a function pointer for each node obtained with `extract`, which erases the type at every step; or erasure at chosen cut points only.
**Leaning.** The program tag and node index.
The calls stay direct, and one frame for a body is the shape [calls-and-recursion](#calls-and-recursion) needs for an activation frame in any case.
**Log.**
2026-12-31: The tag is an empty type whose call returns the source, either a declared struct or the closure type of a lambda, and the plan is recovered from it by a constexpr variable template.
The source, the tree and the plan are in no symbol, the source text is not in the object, and a mangled instruction name averages about 160 characters whatever the size of the program.
Each name still contains the outer receiver's type once.
So a program connected to several receiver types is instantiated once for each, and a long receiver type is paid for at every instruction.
[calls-and-frames](#calls-and-frames) should erase the return receiver for that reason as well as for recursion.
The steps of a term must be read through the plan inside the expansion statement.
When an instruction or a block was given a name there, GCC stored it, and the steps it points at appeared in the executable as template parameter objects; the `nm` check caught it.

### trivial-terms

**Question.** Which terms get a continuation?
**Status.** Answered for a toy language by [linear-encoding](#linear-encoding): only serious terms are instructions.
How a trivial term signals is still open.
The first encoding made every node an instruction, so a constant arithmetic expression of 1023 nodes was a chain of 1023 completions.
A continuation-passing compiler ordinarily separates serious terms, which may call a function, exit or suspend, from trivial ones, which only compute a value.
**Candidates.** Every node is an instruction, or only serious terms are, and a maximal trivial subterm is evaluated in direct style inside the one instruction that needs its value.
**Leaning.** Only serious terms.
**Still open.** A Common Lisp primitive can signal a condition, so few terms are trivial in the strict sense, and the direct-style path needs a way to leave for the signalling path.
**Log.**
2026-12-31: A maximal trivial subterm is evaluated by the instruction that uses its value, as steps on a small scratch array expanded by `template for`.
A program with no serious term is one instruction, whatever its size.
Evaluating a subterm by one function for each node was tried and dropped: a left-nested term of a thousand leaves met `-fconstexpr-depth`, and with `-O3 -g` the inlined calls made GCC's variable tracking take minutes at 4095 nodes.
This order of evaluation is safe only because the toy has no assignment.
In `(+ x (! e))` the read of `x` happens in the instruction after `!`, and in Common Lisp it must happen before it.
So a read of a variable that a serious term could assign is not trivial, or its value has to be saved in the frame before that term runs.

### compile-errors

**Question.** What does an ill-formed Lisp program compile to?
**Status.** OPEN.
**Candidates.** A C++ diagnostic, or a sender that completes with the elaboration error.
The conformance corpus expects malformed programs to complete on the error channel, so the second is needed at least as a mode.
**Log.**
2026-12-30: An exception that leaves the consteval generator is a usable diagnostic on both compilers, because GCC prints its type and its `what()`.
The message can be built during constant evaluation and carries the line and column in the Lisp source: "error: uncaught exception of type 'smd::cps::compile_error'; 'what()': 'line 2, column 5: expected an operator: +, - or *'".
The caret points at the C++ splice and not into the string, and one follow-on error about the failed splice comes after it.
The same exception can be caught by another consteval function, so a mode that turns the error into a sender remains possible.
A free variable that nothing supplies is a different case: it is a constraint failure in `sync_wait`, and its diagnostic is about two hundred lines that name the query `get_x` only near the end.
2026-12-31: In [linear-encoding](#linear-encoding) the parse is the initialiser of a constexpr variable template, and the diagnostic still carries the line and column.
An exception there cannot be caught by another consteval function, so a mode that turns the error into a sender would have to store the parser's result and not its value.
This was reasoned from where the parse now happens and was not tested.

### value-representation

**Question.** What do completions carry, and where does the heap live?
**Status.** OPEN.
**Leaning.** `set_value_t(eval::value)` first, with the heap, function slots and dynamic state in a runtime context reached through the receiver's environment.
Typed completion signatures for fixnum-only code are an optimisation to try after the semantics work.
Multiple values need a choice between a variadic signature, `eval::multiple_values`, and a values register in the context.
**Log.**
2026-12-30: The receiver's environment works as the route to runtime context, both in a constant expression and at runtime.
The toy's free variable is an environment query, read by an instruction at any depth, supplied by the constexpr driver's receiver or by Beman's `write_env`.
The query must declare itself a forwarding query, or Beman's algorithms remove it between the program and the outer receiver.
A program with a free variable is a dependent sender, so leaving the variable unsupplied is rejected at compile time.
Every receiver in the program forwards the query by one call to the receiver outside it, so a lookup costs calls in proportion to nesting depth at `-O0`.
2026-12-31: In [linear-encoding](#linear-encoding) an instruction reads the environment of the program's outer receiver directly from the frame, and a continuation receiver answers `get_env` with that same environment, so a lookup is one step at any depth.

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
**Log.**
2026-12-31: The indirection is taken out of [calls-and-frames](#calls-and-frames) and built first, by [erased-sender](#erased-sender), under the question [erasure](#erasure).
2026-12-31: [erased-sender](#erased-sender) gives the indirection.
A recursive function and Hofstadter's two mutually recursive sequences, written by hand as senders with frames of their own, call through the erased sender and agree in a `static_assert` and at runtime.
A program of the indexed encoding needed no change, either to be called through the facade or to call a function through it, the second as a host sender.
Called from two function bodies it is instantiated once, and without the facade twice; the build counts both.
A body still names the callee where it makes the call.
A `defun` name looked up at call time would hold the function that connects a call and pass it the evaluated arguments, which is what an erased sender already consists of; that was not built.

### erasure

**Question.** Where are senders and receivers type-erased, and what does the erased form cost?
**Status.** Answered for the function boundary, with `int` as the value, by [erased-sender](#erased-sender): a facade of two words on each side, with the callee's frame in an arena or from `new`.
How fine the erasure should be is still open, and [cps-conversion](#cps-conversion) tries both.
Raised by the ruling of 2026-12-31 recorded under [decisions](#decisions-the-exploration-assumes).
A function body is a sender, and the receiver it completes is erased, so that a body does not name its caller and a recursive function does not contain itself.
Erasure below the function, at each continuation, is what would let every serious term be a sender type again, at the cost of an indirect call where the indexed encoding has a direct one.
**Candidates.** `task` from the vendored Beman library; a general erased sender with a table of completion functions and small-buffer storage; a facade written for this project.
**Leaning.** A facade written for this project, with `task` as the baseline to measure against.
`task` is general on purpose: its frame is a coroutine's, allocated for each call, its environment and scheduler are erased, and it keeps a task on the scheduler it started on.
A coroutine cannot run during constant evaluation either, so a program built from `task` has no `static_assert` twin.
More is known about the senders erased inside a compiled program than a general facade can assume.
Their completions are a closed set: one value shape, one error shape, and whatever [control-channels](#control-channels) settles on for an exit.
Their environment is the program's own and its type is known, so no query is erased.
Each is started once and nothing inside a program moves to another scheduler unless a host sender does it.
The size of a function's frame is a constant, so the caller can say where it goes.
**Still open.** Where the callee's frame lives, what an erased receiver is beyond a frame pointer and a function pointer, how much of this survives constant evaluation, and how fine the erasure should be.
**Log.**
2026-12-31: [erased-sender](#erased-sender) built the facade in `erased_receiver.hpp`, `erased_sender.hpp` and `frame_arena.hpp`.
An erased receiver is a pointer to a frame and a pointer to code, 16 bytes.
The environment is stored at the start of the frame it points to, so the receiver has the same size for every environment, and a lookup is one step at any depth of calls.
When there is an error channel the second pointer is to a constant table of two functions; without one it is the function itself.
Another channel for [control-channels](#control-channels) would be one more entry in that table, and the receiver would not grow.
An erased sender is also 16 bytes: a pointer to the sender that holds the arguments and a pointer to the function that connects it.
It refers to that sender and does not own it, so a call has one allocation at most, and an erased sender cannot outlive the arguments it was made from.
Connecting it to an erased receiver gives an owning pointer to the callee's frame, 8 bytes; connecting it to any other receiver gives an operation that holds that receiver in a frame of its own.
2026-12-31: Two places for the callee's frame were built, `new` for each call and a last-in-first-out arena that the environment offers, and one was rejected.
Storage inside the caller's frame cannot hold the callee of a recursive function, because the frame would contain itself; that was reasoned and not built.
The arena asks that calls end in the opposite order to their beginning, so two programs that run at once need an arena each, and it hides a use of a finished frame from the address sanitizer.
A frame that does not fit in the arena comes from `new`.
2026-12-31: The facade runs in a `static_assert`, with two differences under `if consteval`.
The frame always comes from `new`, because an object cannot be made in bytes of another type there.
An operation with a receiver from outside the program connects its callee in `start` and not in `connect`, because GCC loses the address of an object that is still being returned once it is stored in an allocated frame.
The cast from `void *` back to the sender needed nothing special.
2026-12-31: Measured for a call of a recursive function on `g++-16`, with `g++-17` close to it, best of three on a machine with a load near nine.
At `-O3` without sanitizers a call takes 19 ns with `new` and 4.2 ns with the arena, where `task` takes 40 ns with an inline scheduler and 49 ns with its default environment, and an ordinary C++ call 1.2 ns.
At `-O0` the figures are 212, 218, 492 and 589 ns, and 2.7 ns for the C++ call; at `-O3` with sanitizers they are 213, 87, 1130 and 1469 ns.
A frame is 48 bytes, or 64 in an arena, where a `task` allocates 152 bytes with an inline scheduler and 352 bytes with its default environment.
2026-12-31: Erasing at every continuation was measured on a straight line of terms that do no work, so these figures are for the hand-over alone.
Every term is a sender again, and all of them share one operation state type, because the receiver does not say where it leads.
At five hundred terms with tail calls a term takes about 4 ns at `-O3`, where the optimiser removed the indexed chain altogether; about 45 ns with sanitizers, where the indexed one takes 1.9 ns; and 31 to 64 ns at `-O0`, where it takes 7.7 ns.
At five thousand terms it is 320 ns against 4.4 ns with sanitizers, and 133 ns against 24 ns at `-O0`.
Those are single runs of each and vary with the load.
With the driver loop the two are closer: 4.6 ns against 2.1 ns at `-O3` on `g++-16` at five hundred terms, and 4.5 ns against 6.7 ns on `g++-17`.
The loss that matters is the optimiser's: an indexed continuation can be inlined, and nothing can be moved across an erased one.
So erasure belongs at the function boundary and at a term that is really dynamic, and the indexed encoding stays the better one inside a body.
2026-12-31: With tail calls the address of a local in the function that leaves is a hazard, and an erased sender is made from the address of its arguments.
Once inlining puts the two in one function `g++` warns of it, so the call is opened by a function that is never inlined.
With `cl::eval::value`, which is 12 bytes and trivially copyable, five million erased tail completions ran at `-O0` in bounded stack, and GCC warned at each of the facade's two tail calls that the parameter's address might escape.
[calls-and-frames](#calls-and-frames) will meet that warning and has to silence it there or leave the value in the frame.
2026-12-31: The facts about a program's senders that the facade relies on, with what each saves.
The savings against `task` were measured together and not one at a time, so how they divide is reasoned from the code.
The completions are a closed set, so an erased receiver is two words, and a program with no error needs no table and no error path.
The type of the environment is known, so a query is a member access through the frame and not an erased call.
A sender is connected once, so it is moved from, and the erased sender refers to it and needs no allocation, copy or destruction of its own.
A function's frame has a size known where it is made, so it can come from the arena with one comparison and one addition; that is the difference between 19 and 4.2 ns for a call at `-O3`.
Nothing inside changes scheduler, so a call stores no scheduler and does not reschedule when it completes, which `task` has to provide for.
That most completions happen inside `start` was needed only by the chain with the handshake, and calls do not rely on it.
2026-12-31: Review of [erased-sender](#erased-sender).
Nothing the stage found refutes the approach, and the facade is kept as built for the function boundary.
The ruling expected a small loss of efficiency from erasing below the function.
Measured on a term that does no work, the loss is about 4 ns a term at `-O3`, and it takes with it everything the optimiser does across terms, which for the indexed chain meant removing the whole chain.
So the erased receiver is not applied to every continuation: [cps-form](#cps-form) now asks the conversion to say which continuations need it.
The chain figures are single runs on a loaded machine, and at five thousand terms `g++-17` and three of the `g++-16` cases were not run; [cost-at-scale](#cost-at-scale) measures the chain again on both compilers.

### cps-form

**Question.** What is the continuation-passing form, and is making it a separate implementation from encoding it as senders?
**Status.** OPEN, raised by the ruling of 2026-12-31.
The planners of [linear-encoding](#linear-encoding) and [first-order-core](#first-order-core) do two jobs at once: they decide which terms are serious and cut the program there, and they lay the result out as instructions over a frame.
**Leaning.** Two passes.
The first converts the direct-style core tree to a continuation-passing form held as constexpr data, and the second encodes that form as senders and receivers.
The form is the one known to be equivalent to static single assignment: every serious result is bound once, a continuation is a labelled block with parameters, a jump is a call of a continuation, and the parameters of a join are what static single assignment writes as a phi.
In that reading the form is the machine's whole description, and senders and receivers model it: a continuation is a receiver, passing its parameters is `set_value`, a serious application is a sender, and the free variables of a continuation are the frame.
What can be checked about a program is checked on the direct-style tree before the conversion, so the conversion and the encoding need only preserve it.
**Still open.** Whether values travel as continuation parameters or through frame slots, how the conversion marks a continuation that can be entered directly so that not every one is erased, and what the form costs to build during constant evaluation.
**Log.**
2026-12-31: That the conversion is a separate implementation from the encoding is ruled, under [decisions](#decisions-the-exploration-assumes); what stays open is the form.
2026-12-31: After [erased-sender](#erased-sender), the form records for each continuation how it is entered, where before it was one choice for a whole program.
A continuation can be entered directly when every call of it is in the function body that defines it and it does not outlive that body's frame.
It is erased when a function returns to it, when a closure or a nonlocal exit captures it, and when a host sender completes to it.
The subset of [first-order-core](#first-order-core) has no continuation that must be erased, so there the two encoders of [cps-conversion](#cps-conversion) bound the cost from below and above.
[calls-and-frames](#calls-and-frames) is the first stage whose encoder follows the mark.

### stack-depth

**Question.** Does a loop or a tail call run in bounded C++ stack at `-O0`?
**Status.** OPEN, and the gate for the whole idea.
The straight-line half is answered for terms the program performs itself by [linear-encoding](#linear-encoding), and is open for host senders that complete inline.
**Candidates.** `[[gnu::musttail]]` on every completion, or a trampoline that bounces at call boundaries, which in sender terms is a scheduler.
**Still open.** Whether `musttail` survives real receivers with destructors and differing signatures, what the trampoline costs per call, and how the constexpr twin behaves against `-fconstexpr-depth` and `-fconstexpr-ops-limit`.
**Log.**
2026-12-31: [reflected-sender-zero](#reflected-sender-zero) showed that the question is wider than loops and tail calls.
A straight-line program is already a chain of calls as long as the program, and the constexpr twin meets `-fconstexpr-depth` at 167 nodes.
[linear-encoding](#linear-encoding) takes the straight-line half, and [bounded-stack](#bounded-stack) keeps loops and calls.
2026-12-31: A driver loop runs five thousand serious terms in a `static_assert` at default compiler limits and in 416 bytes of stack at `-O0`.
Its largest `static_assert` is between 6200 and 6300 terms, where `-fconstexpr-ops-limit` stops it.
`[[gnu::musttail]]` calls run in 400 bytes of stack at `-O0`, and direct calls take about 96 bytes for each term, 480 KB at five thousand.
Neither goes beyond 250 serious terms in a `static_assert`, because `-fconstexpr-depth` counts a call marked `musttail` like any other.
At `-O3` with sanitizers all three run in 960 bytes, but for direct calls that is the optimiser's choice.
`musttail` holds with receivers of one pointer passed by value through an explicit object parameter; an address of a local that might reach the call draws a warning, and receivers with destructors were not tried.
A host sender that completes inside `start` takes about 1.1 KB of stack for each term in all three ways, so the loop does not bound that case.
It needs a handshake that lets `set_value` return to the driver when `start` has not returned yet, and [host-senders](#host-senders) or [bounded-stack](#bounded-stack) should take it.
2026-12-31: [erased-sender](#erased-sender) found that in continuation-passing form nothing returns until the program has completed, because a callee completes by calling its caller.
So with plain calls the C++ stack grows with the number of calls a program has made, and not with the depth of its recursion, and a loop of ordinary calls would overflow it however shallow it is.
The recursive function takes 160 bytes for each level that way at `-O0`.
With `[[gnu::musttail]]` in the facade and in the bodies it takes none on either compiler, at `-O0` and at `-O3`, and neither do the mutually recursive functions: all of the depth is in frames.
`task` takes 160 bytes for each level at `-O0`, and about 2.5 KB at `-O3` with sanitizers.
2026-12-31: In a `static_assert` the same thing is the limit, because `-fconstexpr-depth` counts a tail call.
The deepest is 61 levels of the recursive function, and only the sixth member of Hofstadter's male sequence, whose recursion is shallow and whose calls are many; a chain of terms with erased receivers stops at 100.
2026-12-31: The facade does not preclude the handshake for a completion inside `start`.
The chain of erased receivers was also written with it: a continuation that is entered while the frame's loop is running leaves its value and its successor in the frame and returns, and the loop goes on.
That runs 5000 terms in a `static_assert` at default limits on both compilers, and up to 19,765 on `g++-16` without meeting a limit.
It is in the caller's frame and changes nothing in the erased receiver, and its flag is for one thread; a callee that may complete on another needs it to be atomic.
It bounds a straight line and not recursion: for that `start` also has to hand the callee back to a loop outside all the frames, and an owning pointer to a frame that has not been started is something it could return.
That last step was reasoned and not built.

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
**Status.** OPEN for the real core tree.
For a toy language the encoding of [linear-encoding](#linear-encoding) grows no faster than the program up to 4095 nodes, and its front end does.
The operation state's type names its whole continuation, so nesting may grow faster than program size.
The budget is set from a baseline measured before the first stage.
**Log.**
2026-12-30: The first measurements are in `metrics/compiled-senders.jsonl`, taken with a generated closed expression of up to 1023 nodes.
Building and splicing the type is cheap: 1023 nodes add about one second to a translation unit and need no compiler limit raised.
Connecting and running it is not.
The continuation chain is as deep as the program is long, whatever the shape of the tree, because each instruction's `start` calls the next one's inside `set_value`.
With default limits the largest program that runs in a `static_assert` has 167 nodes, where `-fconstexpr-depth` (512) stops it, and balanced, left-nested and right-nested trees all stop at the same size.
With that raised, `-ftemplate-depth` (900) stops it just past 1021 nodes; `-fconstexpr-ops-limit` was never reached.
With both raised, 1023 nodes compile in about 30 seconds with 2.3 GB of compiler memory, on both compilers.
Object size is quadratic in program size, because every operation state's type names its whole continuation: 17, 60, 213 and 796 MB in the `Debug` configuration at 127, 255, 511 and 1023 nodes.
Without debug information the 1023-node object is still 40 MB, and nearly all of it is symbol and section names.
At that growth the five-thousand-node program that [cost-at-scale](#cost-at-scale) asks for would need an object of roughly 19 GB in `Debug`, so nesting the continuation in the type does not scale and a later stage has to shorten the names or cut the chain.
The same chain is runtime stack: a straight-line program of 1023 nodes ran in 160 KB of stack at `-O0` where one of 63 nodes ran in 32 KB, so [stack-depth](#stack-depth) concerns program length as well as loops.
2026-12-31: With the encoding of [linear-encoding](#linear-encoding), 1023 nodes with every operator wrapped in the serious operator compile in under five seconds to a 2.2 MB object in `Debug` on `g++-16`, where the first encoding took about 30 seconds and 796 MB.
Node counts here leave out the serious operators themselves, 2047 of them in the largest program.
4095 such nodes take 19 seconds, 1.7 GB of compiler memory and 5.8 MB in `Debug`, and 41 seconds, 1.6 GB and 21 MB in `Asan`; `g++-17` is close to that in each figure.
From 1023 to 4095 nodes, four times the program, wall time grew between 2.1 and 4.1 times, memory between 1.9 and 3.0 times, and object size by at most 3.9 times.
Those ratios include a fixed cost of about 1.4 seconds and 320 MB for the headers.
Without it the serious family's time grew about 5.4 times in `Debug`, and the growth is in the front end: parsing alone goes from 2.5 to 8.7 seconds between 2047 and 4095 nodes, while the time after planning grew about 4.3 times between 1023 and 4095.
The cause inside the parser was not isolated.
Every constant evaluation that walks a large object is suspect, because GCC takes time in proportion to the whole array to read one element of a constexpr array through a pointer.
`g++-16` does that for ordinary reads and `g++-17` does it in `template for`, which made a single expansion over all the steps quadratic on `g++-17`; storing the steps in blocks of at most 64 removed it.
[first-order-core](#first-order-core) should measure the real reader and elaborator separately from the encoding.
A closed arithmetic program is folded to its value by the compiler even at `-O0`, so its object size says nothing; a third family, with the free variable at every other leaf, was added for that reason.
At `-O3 -g` GCC's variable tracking is the cost to watch: an inlined call for each step made it grow much faster than the program.
2026-12-31: For [erased-sender](#erased-sender) the test files take 1.6 to 9.1 seconds each over the two compilers and two configurations, and at most 890 MB of compiler memory, which is the file with a chain of 5000 terms in a `static_assert`.
The `task` baseline costs about the same to compile as the recursive functions it stands beside: 2.2 against 2.6 seconds in `Debug` and 6.3 against 5.5 in `Asan` on `g++-16`.
Times on the loaded machine varied by more than two between batches of three, so a difference smaller than that says nothing.
A chain of 5000 terms with an erased receiver at each has no source to parse and still costs more than the indexed one when optimised: with tail calls and sanitizers 205 seconds against 75, and 115 MB of object against 44 MB.
In `Debug` it takes 24 seconds as the indexed one does, or 17 against 50 with the driver loop, and the object is still larger, 33 MB against 22 MB or 15 MB.
At `-O3` without sanitizers the indexed chain with tail calls did not finish at 5000 terms; it was stopped after ten and a half minutes with the compiler at 9.4 GB.
At 500 terms it takes 11 seconds and 975 MB there, and the driver loop does not have the problem.
The `RelWithDebInfo` configuration is therefore one to measure in [cost-at-scale](#cost-at-scale).

### program-interface

**Question.** What does the user write, and how does a compiled program meet host senders?
**Status.** OPEN.
The payoff that a closure compiler would not give is a Lisp primitive that is a host sender and completes later on another scheduler.
That raises heap ownership, because one program's heap has one owner.
**Log.**
2026-12-31: [erased-sender](#erased-sender) erased `schedule(scheduler) | then(f)` on a `run_loop` run by another thread, and one function frame awaited it twice, resumed on that thread and completed there.
Two such bodies also ran together under `when_all` on two threads.
The frames were released on the thread that resumed, which is safe because only one thread at a time runs a program; two programs that share an arena were not tried and are not supported.
The erased types carry the program's environment and nothing of the host's: a scheduler or a stop token in the receiver outside reaches the program only if the program's environment type is written to keep it.

## Exploration

The exploration lives on a feature branch in its own worktree.
The branch is `compiled-senders`, and each stage is a pull request into it, stacked on the stage before.
During the exploration `-freflection` is a compile option on the playground's own targets.
Making it a flag for the whole build is a decision for the application.

From [first-order-core](#first-order-core) on, the input is the real `core::core_tree`, restricted to the tags a stage supports.
That keeps the reader and elaborator as the way tests are written, and it lets any corpus program whose tags are all supported run on both backends from the first day.

Every stage asserts its results in a `static_assert` and in a runtime test, and passes `make test-matrix` on `gcc-16` and `gcc-17`.
A stage that changes nothing the conformance corpus is built from may leave `cl_conformance_test` out of the four legs.
A cold build of the corpus takes hours for each leg, and a playground stage cannot change its result.
The full matrix runs once on [reflected-sender-zero](#reflected-sender-zero), and again on any stage that touches `src/smd/cl/` or `src/smd/kit/`.
Every stage records compile time, peak compiler memory and object size for its tests.

The stages, in reading order:

1. [reflected-sender-zero](#reflected-sender-zero)
2. [linear-encoding](#linear-encoding)
3. [first-order-core](#first-order-core)
4. [erased-sender](#erased-sender)
5. [cps-conversion](#cps-conversion)
6. [calls-and-frames](#calls-and-frames)
7. [bounded-stack](#bounded-stack)
8. [exits-and-handlers](#exits-and-handlers)
9. [host-senders](#host-senders)
10. [cost-at-scale](#cost-at-scale)

[linear-encoding](#linear-encoding) was inserted on 2026-12-31, after the first stage's measurements.
[erased-sender](#erased-sender) and [cps-conversion](#cps-conversion) were inserted the same day, after the ruling on what counts as compiled to senders.

### reflected-sender-zero

**Answers.** [value-to-type-bridge](#value-to-type-bridge).
**Build.** The first probe as a tested component, with the toy expression language it already has.
**Exit.** The program type is an empty class, and the test binary contains no symbol from the tree or the parser.

### linear-encoding

**Answers.** [operation-state-naming](#operation-state-naming), [trivial-terms](#trivial-terms), and the straight-line half of [stack-depth](#stack-depth).
**Why it was inserted.** [reflected-sender-zero](#reflected-sender-zero) found that object size grows with the square of the program and that the chain of calls is as long as the program.
Both come from the encoding and not from the idea, and [first-order-core](#first-order-core) would meet both on its first corpus programs.
**Build.** A second encoding of the toy language, beside the first.
States and receivers are named by a program tag and a node index, and trivial subterms are evaluated in direct style.
The toy gains one serious operator, so that there is still a chain of completions to measure.
Run a chain of serious terms three ways: direct calls, calls marked `[[gnu::musttail]]`, and a driver loop that each instruction returns to.
Repeat the first stage's measurements on the same generated programs, and add one of about five thousand nodes.
**Exit.** From 511 nodes to 1023 and from 1023 to about five thousand, compile time, compiler memory and object size grow no faster than the program does.
A straight-line program of about five thousand serious terms runs in a `static_assert` and at `-O0`, and the stage states which of the three ways allow it and what each costs.

### first-order-core

**Answers.** [instruction-set](#instruction-set), [value-representation](#value-representation), [compile-errors](#compile-errors), the part of [trivial-terms](#trivial-terms) still open, and the first numbers for [compile-time-cost](#compile-time-cost).
**Build.** A generator from `core_tree` for literals, variables, `if`, `progn`, immediately applied lambdas, and calls to a handful of pure builtins, carrying `eval::value`.
It starts from the encoding of [linear-encoding](#linear-encoding): a program tag, an instruction index and one frame.
Write the same subset once with Beman's `let_value` and `then` for comparison, on small programs only, because that form nests the continuation in the type.
**Amended 2026-12-31, after [linear-encoding](#linear-encoding).** The plan of the toy is a straight line, and `if` is the first term that makes it branch: an instruction needs more than one successor, in all three ways of chaining.
A pure builtin can still signal, as `(+ 1 'a)` does, so the stage has to say how a term evaluated in direct style leaves for the error channel.
A variable is read where the source reads it, or its value is saved in the frame before a serious term runs, so that the encoding is right once assignment arrives.
The reader and the elaborator are measured apart from the encoding, because the toy's front end was the part that grew faster than the program.
**Exit.** The supported corpus entries agree with the machine, and the comparison gives operation-state sizes, instantiation counts and compile times for both instruction sets.
A type error in a builtin completes on the error channel in a `static_assert` and at runtime.
The metrics give the cost of the front end and of the encoding separately.

### erased-sender

**Answers.** [erasure](#erasure), and the indirection that [calls-and-recursion](#calls-and-recursion) needs.
**Build.** A type-erased sender and receiver written for the completions a compiled program has, and not for senders in general.
The erased receiver refers to its continuation and owns nothing; the erased sender is what a caller holds for a function body it cannot name.
Try at least two places for the callee's frame, one of them an allocation for each call.
Write a recursive and a mutually recursive function against the erased types by hand, with the toy's `int` as the value.
Connect a program of [linear-encoding](#linear-encoding) through the erased receiver from two different callers.
Erase a Beman sender that completes on another thread, and resume from it.
Run a chain of serious terms with an erased receiver at every continuation, beside the indexed one.
Write the recursive function with `task` as the baseline.
**Exit.** The recursive functions agree in a `static_assert` and at runtime.
The program connected from two callers is instantiated once.
The cost of a call and of a continuation is measured against `task` and against the indexed encoding, in time, allocation, frame size and compile time.
The stage states which facts about a compiled program's senders the facade relies on, and what each saved.

### cps-conversion

**Answers.** [cps-form](#cps-form).
**Build.** A conversion from the direct-style core tree to a continuation-passing form held as constexpr data, as a pass of its own, for the subset of [first-order-core](#first-order-core).
A checker for the direct-style input, and a checker for the form: every name bound once, every continuation called with the parameters it declares, no serious term in an operand position.
An encoder from the form to senders and receivers as a second pass, tried with indexed receivers and with an erased receiver at every continuation.
**Amended 2026-12-31, after [erased-sender](#erased-sender).** The form records for each continuation whether it has to be erased, as [cps-form](#cps-form) describes, and the checker for the form checks that mark.
The encoder with an erased receiver at every continuation is kept as the upper bound on the cost, measured with `cl::eval::value` and real builtins where [erased-sender](#erased-sender) measured terms that do no work.
**Exit.** The corpus entries that [first-order-core](#first-order-core) supports agree with the machine through the two passes.
The conversion has tests that involve no sender.
Its costs are measured against the single planner of [first-order-core](#first-order-core).

### calls-and-frames

**Answers.** [calls-and-recursion](#calls-and-recursion), [lexical-environment](#lexical-environment).
**Build.** `defun`, recursion, closures and `funcall`, with a function body as a sender behind the facade of [erased-sender](#erased-sender), from the form of [cps-conversion](#cps-conversion).
**Amended 2026-12-31, after [linear-encoding](#linear-encoding).** Every name inside a program contains the type of the receiver the program was connected to, so a body is instantiated again for each caller.
The receiver a function returns to is erased for that reason as well as for recursion.
**Amended 2026-12-31, after [erased-sender](#erased-sender).** The facade's tests use only `int`.
In a probe with `cl::eval::value` GCC warns at `-O0`, at each of the facade's two tail calls, that the address of the parameter may escape, so the stage either leaves the value in the frame or shows the warning to be false and silences it at those two calls.
The stage says whether any value a compiled program passes is not trivially copyable, because the facade completes with such a value by a plain call and the stack is then not bounded.
It builds what [erased-sender](#erased-sender) reasoned about and did not build: a `defun` called by a name that is looked up at the call, and a compiled program that fails through the facade's error channel.
**Exit.** Recursive and mutually recursive functions and an escaping counter closure agree with the machine.
A function called from two places is instantiated once.

### bounded-stack

**Answers.** [stack-depth](#stack-depth).
**Build.** A loop and a tail-recursive function run for ten million iterations under `Debug` and `Asan`, with `musttail` and with a trampoline.
**Amended 2026-12-31, after [linear-encoding](#linear-encoding).** A host sender that completes inside `start` grew the stack by about 1.1 KB for each term in every way of chaining, so the loop body also contains one.
It needs a handshake that lets `set_value` return to whatever started the sender when `start` has not returned yet.
The driver loop during constant evaluation and tail calls at runtime are tried as one program, as [instruction-set](#instruction-set) proposes.
`musttail` is tried with receivers that carry `eval::value` and with frames that have destructors, which the toy did not have.
**Amended 2026-12-31, after [erased-sender](#erased-sender).** In continuation-passing form a callee completes by calling its caller, so nothing returns until the program has completed.
With plain calls the stack therefore grows with the number of calls a program has made.
During constant evaluation `-fconstexpr-depth` counts a tail call too, so in a `static_assert` at default limits a recursive function stopped at 61 levels and Hofstadter's male sequence at its sixth member.
The driver loop bounds the stack of a straight-line program but not of a recursive one.
So the stage builds a loop outside all the frames, to which `start` and a completion hand back the frame to run next.
It tries that loop for constant evaluation alone, with tail calls kept at runtime.
The flag of the handshake is made safe for a callee that completes on another thread.
**Exit.** One approach runs both in constant stack under both configurations, and its cost per call is measured.
The same holds when each iteration performs a host sender that completes inline.
The stage states whether the continuation of a serious term is a receiver at runtime in the approach it chooses.
A recursive function runs in a `static_assert` at default limits to a depth that `-fconstexpr-depth` does not bound.
If only the `static_assert` criterion fails, the checking of a compiled program during constant evaluation narrows to shallow calls, and the machine is the evaluator for anything deeper; the runtime idea is not affected.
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
**Amended 2026-12-31, after [erased-sender](#erased-sender).** The indexed chain of five thousand terms with tail calls did not finish compiling at `-O3` without sanitizers, and was stopped after ten and a half minutes with the compiler at 9.4 GB.
So `RelWithDebInfo`, which here is `-O3` without sanitizers, is measured beside `Debug` and `Asan`, every compile runs under a memory limit, and a compile that is stopped is recorded as a result.
The chain measurements of [erased-sender](#erased-sender) are repeated as best of three on `g++-16` and `g++-17`.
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
2. Whether the exploration uses the real core tree from [first-order-core](#first-order-core) on.
   The plan assumes it does.
3. Whether the exploration is one feature branch closed by a single merge.
   Decided by the user on 2026-12-30: it is, with each stage a stacked pull request into the branch.
4. Whether a program still counts as compiled to senders when the terms inside it are not sender types.
   Raised on 2026-12-31 by [linear-encoding](#linear-encoding); the reasoning is in the log of [instruction-set](#instruction-set).
   Decided by the user on 2026-12-31.
   A function body is a sender, at the least.
   Below that, the compilation of a function may encode its continuation-passing form as senders too, and that needs a type-erasing facade to be implementable at all.
   The facade costs some efficiency and some capability and no correctness, because what is checked is checked before the transformation.
   The change from direct style to continuation-passing style is a separate implementation from the encoding as senders.
   The idea behind the ruling is that continuation-passing style is an alternative to static single assignment and can describe a whole machine, and that senders and receivers can model continuation-passing style.
   The facade is built now, by [erased-sender](#erased-sender), and it is not `task`, which is general where this can be specific.
   The indexed encoding of [linear-encoding](#linear-encoding) stays as one way to encode the inside of a function, to be measured against the erased one, under the conditions it was assumed on: nothing of the tree or the plan reaches the executable as data, and at runtime the continuation of a serious term is a receiver completed through `set_value`.
