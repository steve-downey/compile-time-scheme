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
For the real core tree [first-order-core](#first-order-core) indexes templates over a static plan instead, which also carries literals that are not structural values.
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
2026-12-31: [first-order-core](#first-order-core) used the second candidate, templates indexed by position over a static plan, for the real core tree.
The sizes of the front end's arenas are computed from the source text, and the elaborated program is one constant that the plan is made from.
Strings and the digits of large integers reach the program as pointers into static storage made with `define_static_string` and `define_static_array`, held in a plan step.
Only values of structural types can be in a plan, so a literal is a few scalars there and becomes an `eval::value` in the instruction.

### instruction-set

**Question.** Are the senders Beman's algorithms or types this project writes?
**Status.** Answered for first-order code by [first-order-core](#first-order-core): one hand-written sender type for a program, and not the standard's algorithms.
Only hand-written types can have a constexpr twin.
What a call of a function and a host sender need is open.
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
2026-12-31: [first-order-core](#first-order-core) compiles the real core tree with one sender type, `core_program`, in the encoding of [linear-encoding](#linear-encoding).
A conditional needed no new sender: an instruction that ends in a branch has two successors, chosen in the driver loop by returning one of two indices and in the tail-calling form by one of two `musttail` calls.
The same subset was written with `let_value` and `then`, and the standard's algorithms do not suffice for it.
Nothing in them completes with a value or an error according to a value, short of throwing, and nothing chooses between two senders of different types, so the comparison has two hand-written senders of its own.
A hand-written sender whose `connect` is not `noexcept` makes `let_value` add an `exception_ptr` completion to the whole program.
The vendored `let_value` gives its function an rvalue where the standard gives an lvalue.
2026-12-31, [first-order-core](#first-order-core): the comparison on `g++-16` in `Debug`, where a translation unit that only reads and elaborates the program takes 8.4 seconds.
A sum of 4, 8 and 16 terms has an operation state of 864, 1784 and 3600 bytes with `let_value`, and of 56, 64 and 80 bytes in the linear encoding with the receiver included.
The linked program is 42, 101 and 245 MB, against 9 MB.
Beyond the front end, 4 and 8 terms take 7.6 and 10.9 seconds with `let_value` against 5.1 and 5.2, and the compiler specialises 58 and 76 thousand more function templates against 41 thousand for both sizes.
At 16 terms `let_value` exceeds the default `-ftemplate-depth` of 900, so it has no result without raising a limit.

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
2026-12-31: [first-order-core](#first-order-core) kept this naming for the real core tree, and one frame of `eval::value` serves arguments, bindings and results.
A variable bound by `let` is the place where its value was computed, so binding costs no copy.
A reference to the plan, `constexpr auto const &plan = ...`, inside an instruction put the plan in the `-O0` executable, and the `nm` check caught it; the plan must be read only in the initialisers of constants.
Those constants reached the executable too, and no check caught that until this stage looked at the read-only data by hand.
At `-O0` both compilers store the value of a `constexpr` local of class type under the bare name of the variable, such as `step.12`, so the steps of the plan were in the executable as data; the toy of [linear-encoding](#linear-encoding) had the same leak, and its claim that nothing of the plan reaches the executable was wrong at `-O0`.
Declaring such a constant `static constexpr` removes it, because a static constant that is only read in constant expressions is not emitted.
Both encodings do so now, and the symbol check rejects any stored local constant.

### trivial-terms

**Question.** Which terms get a continuation?
**Status.** Answered for first-order code by [linear-encoding](#linear-encoding) and [first-order-core](#first-order-core): only serious terms are instructions, and a builtin that can signal is not serious for that reason alone.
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
2026-12-31: [first-order-core](#first-order-core) finds that no builtin of its subset is serious, although most can signal.
A signal from a builtin either leaves the program for good or runs a handler as a subroutine; no restart of the machine returns a value to the builtin that signaled.
So a builtin evaluated in direct style returns a diagnostic if it signaled, and the instruction that runs it then leaves for the error channel.
With that line a whole program of the subset is one instruction, conditionals included.
The other line was built too: with `cut::signals` every builtin that can signal ends an instruction and completes a continuation receiver on one of its two channels.
Both give the same results on every supported corpus entry.
A conditional whose arms contain no serious term stays in direct style in either, as a forward skip over steps, and only one with a serious arm becomes a branch between instructions.
The rule was read from the machine's source for the builtins of this subset; a builtin that calls a function, and `cerror`, are serious because control does come back to them.
A read of a variable copies it to the place of the term that reads it, at the position the source has it, so a later write cannot change what was read.
There is no assignment yet to test that with; `(let ((c (cons 1 2))) (+ (car c) (car (rplaca c 10))))` tests the order of a read and a write in the heap, and gives 11 as the machine does.
2027-01-01: Review of [first-order-core](#first-order-core).
Nothing the stage found refutes the approach for first-order code, but the subset has no call, loop, exit or suspension, so it does not test the hard part.
With no serious term a compiled program is one sender around direct-style code, with no receiver inside it.
That is what the ruling under [decisions](#decisions-the-exploration-assumes) calls a function body that is a sender, and its condition that the continuation of a serious term is a receiver holds vacuously, because there is no serious term.
What senders add between terms has to be shown by calls, handlers and host senders, in [calls-and-frames](#calls-and-frames), [exits-and-handlers](#exits-and-handlers) and [host-senders](#host-senders).
The stage also found that the check [linear-encoding](#linear-encoding) made for compiler data in the executable missed the steps of a compiled program's plan at `-O0`; the log of [operation-state-naming](#operation-state-naming) has the entry, and both encodings are corrected.
2027-01-01: In [cps-conversion](#cps-conversion) the line between trivial and serious terms is a parameter of the conversion, and both settings agree with the machine on every supported corpus entry.
Some terms can signal and are trivial in both settings: a constant that is made in the heap, which can be full, a variable with no value and a call of an undefined function.
So trivial cannot mean that a term does not signal; it means that control does not come back into the middle of it.
What a signal does ask is that the term not be moved past a serious one, and the conversion names such a term at the place the source has it, as [cps-form](#cps-form) describes.

### compile-errors

**Question.** What does an ill-formed Lisp program compile to?
**Status.** Answered by [first-order-core](#first-order-core): a diagnostic by default, and an error completion on request.
An error found after reading has no position.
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
2026-12-31: [first-order-core](#first-order-core) has both modes for the real front end, chosen by a template parameter of the program.
By default a program that does not read or elaborate fails a `static_assert` whose message is the front end's, with the line and column.
In the other mode the program compiles and completes on the error channel with the same `parse_error`, position included, as the machine gives for that source.
That mode works as the entry above supposed, by storing the front end's result and not its value.
A form that the compiler does not support is always a diagnostic, which names the form.
An error found by the macro expander or the elaborator has no position, because their diagnostics and the core tree carry none, so the message is all there is.
An unbound variable or an undefined function is not malformed, and compiles to a program that signals when it reaches the term, as the machine does.
2026-12-31, [first-order-core](#first-order-core): null cannot stand for "no error" in code that has to run during constant evaluation.
With `-fsanitize=undefined`, which the `Asan` configuration includes, neither GCC 16 nor GCC 17 accepts the comparison of a string literal's address with null as a constant expression, so a program that signalled had no constant result in that configuration while it worked in `Debug`.
The compiled program now returns an optional message.
`parse_error`'s own `==` makes the same null test, so two errors cannot be compared in a `static_assert` in that configuration, and the tests use a comparison of their own; changing `smd::kit::foundation::parse_error` was outside this stage.

### value-representation

**Question.** What do completions carry, and where does the heap live?
**Status.** Partly answered by [first-order-core](#first-order-core): a frame slot holds an `eval::value`, and the heap is the machine's, supplied by the environment.
Functions as values, and roots for a collector, are open.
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
2026-12-31: In [first-order-core](#first-order-core) a frame slot holds an `eval::value` unchanged: 12 bytes, trivially copyable, an immediate or a handle into the heap.
The heap is the machine's `eval::heap`, owned by whoever runs the program and reached through the environment, because a result can be a handle and the operation state is gone when the result is read.
A program completes with `set_value_t(eval::value)` or `set_error_t(parse_error)`.
`eval::value` cannot be a constant inside a plan, though: it is a `std::variant`, which is not a structural type, so it can be neither a template argument nor an element of `define_static_array`.
`symbol_id` is not structural either, because its member is private.
The adapter is a plan step made of scalars, from which the instruction builds the value.
Strings, large integers and ratios are made in the heap each time the term runs, as the machine makes them.
A symbol is an index into the table that the front end filled for that one program, and the names are not in the executable.
So two programs compiled separately do not agree on a symbol other than the predefined ones, and a program cannot print one; a later stage that needs either has to give the runtime context a table of names.
2027-01-01: In both encoders of [cps-conversion](#cps-conversion) a value lives in a slot of the frame and a receiver is completed with its address, and the reasons are in the log of [cps-form](#cps-form) and of [erasure](#erasure).
The program as a whole still completes with an `eval::value` by value, because its frame can be gone when the value is read.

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
The chain figures are single runs on a loaded machine, and at five thousand terms `g++-17` and five of the `g++-16` cases were not run; [cost-at-scale](#cost-at-scale) measures the chain again on both compilers.
2027-01-01: [cps-conversion](#cps-conversion) measured an erased receiver at every continuation with `cl::eval::value` and real builtins, as a chain of 512 calls of `1+`, each a serious term, on both compilers.
Each serious term is a sender again, `builtin_call`, connected to an erased receiver whose type does not say where it leads, so every term of every program has the same operation state type.
With the driver loop a term takes 696 ns against 608 at `-O0`, 952 against 679 at `-O3` with sanitizers, and 51 against 45 at `-O3` without, for erased against indexed on `g++-16`; `g++-17` gives 687 against 612, 968 against 688, and 55 against 46.
With tail calls the difference is within what repeated runs vary by, except with sanitizers, where it is 836 against 668 ns.
So at `-O3` erasing every continuation costs about 6 to 9 ns a term in the loop, 14 to 20 per cent, where a term that does no work seemed to cost several times as much erased.
The work of applying a builtin is the rest: a program evaluated in direct style, with no continuation, takes 37 ns a term.
The operation state grows by a constant, from 40 to 112 bytes, or 104 with tail calls: the environment, the one running term and what the loop needs.
This chain calls one builtin in a row, which a processor predicts well, so it is not evidence about a program that branches.
The cost is small enough that erasing below the function is a choice to make for other reasons, and the reasons against it are the compile-time cost and that nothing can be optimised across it.
2027-01-01: Completing an erased receiver with an `eval::value` by value draws GCC's `-Wmaybe-musttail-local-addr` at `-O0` on both compilers, at both of the facade's tail calls and at the continuation's own `set_value`, and not at `-O3`.
So the erased encoder completes with a pointer to the value, which is in the frame already; nothing then refers to a parameter, and none of the three warns.
At `-O3` with sanitizers the same warning came back for other locals.
Those of the error path and of the builtins' results were inlined into the function that makes the tail call, and the work is now done in functions that are not inlined.
The last was the erased receiver itself, a temporary whose address GCC's own dump shows going only to the sanitizers' checks, so that one is false; it is silenced by a pragma around the one call in `erased_receiver.hpp`, and nowhere else.
Whether the warning appears depends on what the compiler inlined, so a program that compiles without it is no evidence for the next one.
[calls-and-frames](#calls-and-frames) should pass values through the frame in the same way, and should know that the pragma also hides a real escape of a by-value argument at that call.

### cps-form

**Question.** What is the continuation-passing form, and is making it a separate implementation from encoding it as senders?
**Status.** Answered for first-order code by [cps-conversion](#cps-conversion): names defined once and labelled continuations with parameters, converted to and encoded in separate passes, with values in frame slots.
How a continuation that is held by a closure, a nonlocal exit or a host sender is marked is OPEN.
The planners of [linear-encoding](#linear-encoding) and [first-order-core](#first-order-core) do two jobs at once: they decide which terms are serious and cut the program there, and they lay the result out as instructions over a frame.
**Leaning.** Two passes.
The first converts the direct-style core tree to a continuation-passing form held as constexpr data, and the second encodes that form as senders and receivers.
The form is the one known to be equivalent to static single assignment: every serious result is bound once, a continuation is a labelled block with parameters, a jump is a call of a continuation, and the parameters of a join are what static single assignment writes as a phi.
In that reading the form is the machine's whole description, and senders and receivers model it: a continuation is a receiver, passing its parameters is `set_value`, a serious application is a sender, and the free variables of a continuation are the frame.
What can be checked about a program is checked on the direct-style tree before the conversion, so the conversion and the encoding need only preserve it.
**Still open.** How the conversion marks a continuation that is held and not called, and why laying the form out costs more than converting to it does.
Whether the form is worth its cost is open as well, and only a program with calls can show it.
**Log.**
2026-12-31: That the conversion is a separate implementation from the encoding is ruled, under [decisions](#decisions-the-exploration-assumes); what stays open is the form.
2026-12-31: After [erased-sender](#erased-sender), the form records for each continuation how it is entered, where before it was one choice for a whole program.
A continuation can be entered directly when every call of it is in the function body that defines it and it does not outlive that body's frame.
It is erased when a function returns to it, when a closure or a nonlocal exit captures it, and when a host sender completes to it.
The subset of [first-order-core](#first-order-core) has no continuation that must be erased, so there the two encoders of [cps-conversion](#cps-conversion) bound the cost from below and above.
[calls-and-frames](#calls-and-frames) is the first stage whose encoder follows the mark.
2027-01-01: [cps-conversion](#cps-conversion) built the form, its two checkers, the conversion, an interpreter of the form that is not a sender, and two encoders.
The form is this, and `cps_form.hpp` is its definition.
A *name* is a number that stands for one value.
A *continuation* is a labelled block: its parameters, which are names; the continuation it is defined in, which is its scope; the function body it belongs to; a mark for how it may be entered; a list of bindings; and one end.
A binding defines a name as the value of a trivial term.
An end is a *jump*, which calls a continuation with the value of a trivial term; a *branch*, which calls one of two continuations without arguments according to whether a trivial term is `nil`; or a *perform*, which applies an operator to trivial operands and calls a continuation with the result.
Only a perform contains a serious term.
One label, `return`, is the continuation that the body was given, so a serious term in tail position is performed straight into it.
A *trivial term* is a constant, a name, a builtin applied to trivial terms, a conditional with trivial parts, a name bound to a trivial term inside another, or a term that signals.
Terms are stored in postorder in one array, a node saying how many nodes its term has, so a term is a range of that array and its operands are found from the end.
Execution begins at the first continuation, which has no parameters and no caller.
For `(let ((x 4)) (+ (if (evenp x) (* x 10) (car x)) 1))`, with every builtin that can signal serious, the printed form is:

```text
k0():
  perform (EVENP 4) k1
k1(v0) direct:
  if v0 k2 k3
k2() direct:
  perform (* 4 10) k4
k3() direct:
  perform (CAR 4) k4
k4(v1) direct:
  perform (+ v1 1) return
```

With the default of [trivial-terms](#trivial-terms) the same program is one continuation: `k0(): return (+ (if (EVENP 4) (* 4 10) (CAR 4)) 1)`.
2027-01-01: What the form shares with static single assignment, and what the checker for the form, `check_cps.hpp`, does about each property.
Single definition: a name is defined once in the whole program, as a parameter, by a binding or inside a term, and the checker rejects a second definition even where the first is out of scope.
Dominance: a use of a name is dominated by its definition, and the checker enforces it by scope and computes no dominators.
A continuation sees its own names and those of the scopes around it, and can be called only from inside the scope it is defined in, so control cannot reach it without passing through the continuation that defines its scope.
That argument was also tested: for each supported corpus entry and both settings of `cut`, a dominator computation that ignores scopes found every use dominated.
Scope is the stronger rule, so the checker rejects some forms that are correct as static single assignment, and the conversion makes none of those.
Phi at joins: the parameter of a continuation that is called from more than one place is the phi, and the value each caller passes is the phi's operand for that edge.
The checker enforces that every call passes as many values as there are parameters, which is what a phi with an operand for each edge means.
It does not ask that a parameter be needed, so the form need not be minimal, and a parameter can have one caller, as the result of every perform has.
Beyond static single assignment the checker enforces that a term in an operand position has no serious term in it, that every position in the form exists, and that a continuation which has to be erased is marked so.
2027-01-01: The mark is computed, not decided by the conversion: a continuation is marked erased when a call of it comes from another function body than the one it belongs to, and direct otherwise.
No program of this subset has a second body, so every mark the conversion makes is direct, and the rule was seen to fire only on a form built by hand.
A mark that is erased without need is accepted, because that is slower and not wrong.
What the rule does not cover is a continuation that is held and not called, by a closure, a nonlocal exit or a host sender, because the form has no term yet that holds one; [calls-and-frames](#calls-and-frames) and [exits-and-handlers](#exits-and-handlers) have to extend `required_entries` with the terms they add.
2027-01-01: The leaning that trivial terms are never named is corrected in three cases.
A term is named when a variable is bound to it, unless it is a constant that needs no heap or another name, and then the variable is that constant or that name.
A term that has an effect or can signal is named when a serious term comes after it, because it must not move past that term: in `(list 1 "a" (car nil))` the string is made before `car` runs.
A term evaluated only for its effect is named, and nothing uses the name.
A read of a variable needs no such rule while there is no assignment, because the variable is a name and a name has one value: `(let ((x (1+ 1))) (+ x (1+ x)))` ends in `(+ v0 v1)`.
An assigned variable has to become a cell, and a read of a cell is an effect like the string above, to be named where the source has it; that is reasoned and not built.
2027-01-01: Nothing of the encoding had to go into the form: no place in a frame, no position of an instruction, and no sender.
The form is never a template argument as a whole, so it did not have to be structural.
Its parts are, because `define_static_array` stores it between the conversion and the layout, and that costs what it cost the plan: constants are kept as scalars instead of `eval::value`, and text and digits are ranges of a pool instead of strings.
Inside one constant evaluation, and at runtime, the form is vectors, which is how the tests use it.
It is a constant of its own so that `-fconstexpr-ops-limit` applies to the conversion and to the layout separately.
2027-01-01: Whether values travel as parameters or through frame slots is answered by both, one on each side of the encoder.
In the form a value arrives as the parameter of a continuation, and the continuations in its scope use it by name.
In both encoders it lives in a slot of the frame: a continuation can use it after any number of others have run, and a receiver that carried its free names would grow with them, while a frame pointer does not.
What a receiver is completed with is a pointer to that slot, and the block that performs a term leaves the result in the slot of the parameter, so that usually nothing is copied.
A name whose scope has not ended can be dead, and the first layout gave each name in scope a slot of its own: a chain of 512 calls, where each continuation is in the scope of the one before, had a frame of 6168 bytes against the 40 of the single planner.
Scope says which names may be used and liveness which are, and the frame is the live ones.
So the layout computes the free names of each continuation and of those it can reach, and gives a slot to another name when its own is dead; the chain's frame is 40 bytes again.
Those same sets are what a closure has to capture and what a call has to keep.
2027-01-01: Where the layout puts a parameter matters as much as reusing places does.
Its first version kept a parameter where the first call left the value, which saves a copy, and that is above whatever operands were being computed there.
Every later place was then as high, and a sum of 1024 terms with a conditional at each join had a frame of 48 places against the single planner's 6.
A parameter now goes directly above the names that are live, and a caller that left the value higher copies it down; the same program has 8 places, and balanced sums and chains have as many as the single planner's.
The corpus and the random programs agreed with the machine before and after, so agreement says nothing about the width of a frame, and only measuring it against the other planner showed this.
2027-01-01: What the form costs to build during constant evaluation is in the log of [compile-time-cost](#compile-time-cost).
For a balanced sum of 1024 terms with every builtin that can signal serious the form is 90 KB, its layout 115 KB and the single planner's plan 131 KB; with the default of [trivial-terms](#trivial-terms) the form is 41 KB.

2027-01-01: Review of [cps-conversion](#cps-conversion).
Nothing it found refutes the approach, and the hard part is no better supported than it was.
The subset has no call, so every mark the conversion makes is direct, and with the default of [trivial-terms](#trivial-terms) a program is one block that returns.
What the two passes give so far is separation: tests of the conversion with no sender in them, a checker for each side, an interpreter that tells a fault of the conversion from a fault of the encoding, and two encoders from one form.
They cost compile time: on the chain of 512 terms the form's indexed encoder ran as fast as the single planner's program, 45 against 47 ns a term at `-O3` on `g++-16`.
At default limits the largest program through the two passes is about a quarter of the single planner's, and a compile of a tree of 1024 terms built by hand takes up to twice as long.
The layout is the dearer pass and its cost was not taken apart.
The new encoders chain by the driver loop and by tail calls and not by plain calls.
In the slices of the corpus for the two encoders only the first 32 entries run in a `static_assert`, as the amendment of 2027-01-01 to the rules for every stage allows.
Run again after the stage was handed back, on `g++-16` in `Debug` and in `Asan`: the three test executables of the package pass, and the one for the form has 19532 assertions in 83 test cases.
The stage was written on the branch of [first-order-core](#first-order-core) and rebased onto that of [front-end-memory](#front-end-memory), which adds no C++, so its four legs were not built again.
The single planner stays as the measure for the two passes, and [calls-and-frames](#calls-and-frames) builds on the form.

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
2026-12-31, [first-order-core](#first-order-core): with the real builtins, a chain of 512 calls of `1+`, each an instruction of its own, runs in 400 bytes of stack at `-O0` in the driver loop and 384 bytes with tail calls on `g++-16`, the same as 64 of them, and in 82 KB with direct calls, about 160 bytes for each.
A conditional reaches either successor by a `musttail` call, which the compiler accepts, so it should add no stack, but that was not measured.
With the default cut there is one instruction, so nothing is chained and the stack does not depend on the chain choice.
These are the bytes between the caller and the receiver's completion, so they leave out what a builtin uses while it runs.
2027-01-01, [cps-conversion](#cps-conversion): a chain of 512 calls of `1+`, each with a continuation, runs in 464 bytes of stack at `-O0` with the driver loop and 368 with tail calls for the indexed encoding of the form, and 560 and 432 with an erased receiver at each, the same as a chain of 64.
At `-O3` with sanitizers the most is 1248 bytes, and without them 240.
The handshake that [erased-sender](#erased-sender) described for a completion inside `start` is what the erased encoder's loop uses, with the successor left in a local of the loop and not in the frame, because the block that completes the program may not touch the frame afterwards.

### control-channels

**Question.** How do `block`, `tagbody`, `catch`, `unwind-protect` and the condition system map onto three completion channels?
**Status.** OPEN.
A `return-from` whose block is lexically visible in the same function can complete the block's receiver directly, which is what the continuation-passing form is for.
An exit that crosses a function boundary needs `set_stopped` with the target and payload in the context, as the `smdlisp` backend did.
`handler-bind` runs its handler without unwinding, so it needs a handler stack in the context and no channel at all.
**Log.**
2026-12-31: [first-order-core](#first-order-core) uses the error channel for what the machine calls `outcome` with a `parse_error`, which is a signal that nothing handles.
A handler has to run before that completion, so [exits-and-handlers](#exits-and-handlers) needs a call at the point where a direct-style builtin has returned its diagnostic; the encoding has exactly one such point for each step.
That was reasoned and not tried.

### higher-order-builtins

**Question.** What replaces the machine frames behind `mapcar`, `sort` and the keyed sequence functions?
**Status.** OPEN.
**Candidates.** A Lisp prelude compiled with each program that uses it, or hand-written sender algorithms.

### compile-time-cost

**Question.** What does compiling a program this way cost in time, memory, symbol length and object size?
**Status.** Measured for first-order programs by [first-order-core](#first-order-core), and OPEN at the size that [cost-at-scale](#cost-at-scale) asks for.
The encoding's cost is small and the front end's memory grows with about the square of the program, which stops a program at around a hundred terms.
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
2026-12-31: [first-order-core](#first-order-core) measured the real front end and the encoding apart, and the front end is the cost that grows.
In `Debug` on `g++-16`, a translation unit that only reads and elaborates a balanced sum of 16, 32, 64 and 96 terms takes 7.6, 8.3, 10.5 and 13.6 seconds, and 0.9, 1.3, 3.1 and 5.9 GB of compiler memory.
From 64 to 96 terms memory grows 1.9 times for 1.5 times the program, which is close to its square.
Planning, instantiating and running the program in a `static_assert` adds 6.2, 6.3, 6.5 and 6.9 seconds, and at 96 terms 0.1 GB.
Nearly all of that addition is fixed, and it is the interpreter's builtins: every one of them is behind the one function that applies a builtin, and a translation unit with a single call of that function and no program takes 4.7 seconds of compiler time and 13 MB of object more than one without.
The object is 14.9 MB at 16 terms and 15.1 MB at 96.
`Asan` and `g++-17` give the same shape.
The cause inside the front end was not isolated; the compiler keeps the memory of a constant evaluation until it ends, and the front end copies trees and tables of fixed capacity, so the copies are suspect.
The encoding alone was measured with a core tree built by hand.
For sums of 64, 256 and 1024 terms it adds 5.7, 9.0 and 13.6 seconds to building the tree, and the whole compile of the largest takes 1.7 GB, so it grows much more slowly than the program.
With every builtin made an instruction of its own 1024 terms add 19.6 seconds, and the object is 29.5 MB against 16.6 MB.
Without the front end the largest sum that runs in a `static_assert` at default limits has about 1500 terms, where `-fconstexpr-ops-limit` stops it.
At default compiler limits the largest balanced sum that compiles and runs in a `static_assert` within 12 GB has 122 terms, and needs 9.7 GB; 127 terms need more than 18 GB, and at 128 `-fconstexpr-ops-limit` is exceeded as well.
The largest sum with a conditional at each join has 27 terms, and the deepest nest of bindings has 25, stopped in the same way, and a chain of calls stops at 92 by `-fconstexpr-depth`.
In each family the limit is the same for reading and elaborating alone, so the encoding is never what stops a program.
Checking the 1002 supported corpus entries this way is expensive in itself, because each entry is read and elaborated, and run on the machine, during constant evaluation: 32 entries take two minutes and 2.2 GB to compile in `Debug` and over three minutes and 3.4 GB in `Asan`, and the test executable is 0.6 and 1.2 GB.
A later stage that supports more of the corpus should not multiply that, for instance by checking most entries at runtime only.
2027-01-01: [front-end-memory](#front-end-memory) found the cause of the front end's growth, and corrects what stopped the largest programs above.
The sizes of 122 terms, 27 conditionals and 25 bindings are where the default `-fconstexpr-ops-limit` of 33554432 is exceeded, and not where memory runs out.
GCC then needs far more memory to report the error: a nest of 26 bindings takes 4.3 GB when the limit is raised and 11.8 GB when it is not.
That GCC evaluates the program again to explain the failure is the likely reason, and was not verified in the compiler.
With the limit raised and the front end unchanged, a sum of 125 terms takes 9.4 GB, and about 140 would reach 12 GB at the measured growth.
With the front end changed as [front-end-cost](#front-end-cost) describes, memory grows by about 0.7 MB for each datum node, and a sum of 2500 terms, which is 4999 core nodes, reads and elaborates in 5.5 GB and 40 seconds.
At default limits the changed front end stops at 190 terms, 47 conditionals, 64 bindings and 126 small forms, each by the count of operations, so a larger program needs the option.
These sizes are for reading and elaborating alone: planning and instantiating a program of that size from source was not tried.
2027-01-01: [cps-conversion](#cps-conversion) measured its two passes against the single planner, and the second pass is the dearer one.
In `Debug` on `g++-16`, for a core tree of a balanced sum of 1024 terms built by hand, with every builtin that can signal serious, planning adds 1.9 seconds to building the tree, converting adds 2.7, and laying the form out adds 6.7 more.
At 256 terms the three are 1.1, 1.3 and 1.7 seconds, so the layout grows about as fast as the program.
The whole compile of the largest is 23.0 seconds and 1.3 GB with the planner, 29.8 seconds and 2.4 GB with the indexed encoder, and 32.0 seconds and 1.8 GB with the erased one; the objects are 29.4, 26.1 and 42.1 MB.
The parts were separated by compiling the tree alone, then the tree with each pass added, so each figure is a difference of two compiles.
At default limits the largest balanced sum from a tree built by hand that runs in a `static_assert` has about 375 terms through the two passes and about 1450 through the planner.
What stops it is `-fconstexpr-ops-limit` in the layout; the conversion alone passes at 700 terms and exceeds the limit at 1400.
With tail calls `-fconstexpr-depth` stops a sum at about 158 terms in the indexed encoding and 96 in the erased one.
The layout computes the live names of every continuation as sets in vectors, which is suspect for its constant factor; that was not isolated.
From source, at the sizes the front end can handle, the difference is small: 64 terms take 18.3 seconds through the planner, 21.3 indexed and 24.0 erased, and 3.2 GB in each case.
About one second of that is the headers, which cost 0.7 to 1.1 seconds and 0.1 GB more than the planner's.
Timings of the sums and chains by hand were taken at a load of 2 to 5, and those from source at a load near 10 in interleaved rounds, where repeated runs differed by as much as two times; peak memory, object size and limits do not depend on the load.
At `-O3` a closed program is folded to its value, so its object says nothing about the encoding.
A chain of 512 calls with an argument known only at runtime was compiled for that: 12.2 MB through the planner, 11.6 indexed and 15.2 erased.
2027-01-01: Checking the 1002 supported corpus entries at runtime, with both encoders, three settings each, costs about half of what checking the planner in a `static_assert` for each entry did: 2157 against 4479 seconds of compiler time in `Debug` on `g++-16`, 4088 against 8811 in `Asan`, and a test executable of 0.4 against 0.6 GB and 0.6 against 1.2 GB.
Those are sums over translation units that were built six at a time.
2027-01-01: With a conditional at each join [cps-conversion](#cps-conversion) costs more against the planner than it does for a plain sum.
For 1024 terms the whole compile takes 26 seconds and 1.5 GB through the planner, 53 seconds and 2.3 GB with the indexed encoder, and 49 seconds and 2.2 GB with the erased one, in rounds interleaved at a load near 8.
In such rounds the tree alone took 7 seconds, the tree and the conversion 13, and the layout added 25, where the same step taken on its own at a load near 12 added 10; so the layout is the cost, and its size is known only within a factor of about two.

### front-end-cost

**Question.** Why does reading and elaborating a program during constant evaluation take compiler memory that grows faster than the program, and what would make it grow in proportion to the program?
**Status.** Answered by [front-end-memory](#front-end-memory): one function of the elaborator copies every node it has produced so far at every node, and with that function building its tree in place the memory grows in proportion to the program.
The change was tried on a copy of the headers and is not on `main`; raised by [first-order-core](#first-order-core).
On `main` today, a balanced sum of 96 terms takes 5.9 GB to read and elaborate, and the encoding adds 0.1 GB.
At default limits 122 terms is the largest sum that reads and elaborates, and what stops the next one is the count of operations; with that limit raised, 125 terms take 9.4 GB.
The machine is fed by the same front end, so the project has this cost already.
It matters here because it sets the size of program that can be compiled from source, and [cost-at-scale](#cost-at-scale) asks for a thousand and five thousand nodes.
**Candidates.** Copies of trees and tables whose capacity is fixed, which the compiler keeps until the constant evaluation ends; capacities computed from the source that are much larger than what is used; each pass of the macro expander and the elaborator making a tree of its own; the symbol table.
The compiler itself is a candidate too, if a construct costs memory in proportion to an object's size where the language does not require a copy.
**Still open.** Whether the proposed changes land on `main`, which is a decision for the front end and not for this exploration.
The 0.7 MB for each datum node that remains was attributed to the evaluation of ordinary calls from unit costs, and was not taken apart further.
The instance of `traverse` for `static_vector` passes its accumulator by value in the same way, and was neither changed nor measured.
**Log.**
2027-01-01: [front-end-memory](#front-end-memory) measured the reader, the macro expander and the stages of the elaborator separately, each as a constant evaluation that stops after it.
Memory follows the square of the number of nodes in the datum tree: 61 to 63 KB for each node squared in all four generated families, from 140 nodes up, where the same figure for characters varies from 10 to 15 KB.
It does not follow the capacities: a sum of 64 terms takes 3.07 GB with room for 256 or 2048 datum nodes and for 192 or 2048 core nodes, because GCC stores the unused part of an array compactly.
Nearly all the growth is in one place.
`elaborator::detail::lower_atoms` maps the leaves of the tree with `traverse`, whose instance for `tagged_tree` folds the nodes through the applicative of `result` with the list of nodes so far passed and returned by value.
At 96 terms that function accounts for 5.0 of the 5.9 GB; reading and expanding take 0.2 GB more than the 0.5 GB of the headers, and everything after it takes 0.2 GB.
One step copies each node already held about ten times in the source, and measured alone it costs 111 KB for each held node, which is 58 plain copies.
Calling the step's function directly costs 5.8 KB, so the typeclass machinery multiplies the cost by 19, but the square comes from the accumulator.
A plain copy of a tree costs 1.9 KB for each node in use, and 2.2 KB for a core tree, on `g++-16`.
For an array of `int` a copy costs 17 bytes for each element, a parameter by value 34, and a parameter by value that is returned and assigned 85; a move costs the same as a copy, and a reference costs nothing.
`g++-17` gives the same figures.
A copied `std::vector` costs 3.2 KB for each `int`, about 190 times an array, so replacing the fixed arrays by vectors would make a front end that copies worse; moving a vector is nearly free.
GCC keeps every one of these copies until the constant evaluation ends.
A program that passes an array of 4000 elements through a function 4000 times takes 704 MB in `g++-16`, 699 MB in `g++-17` and 62 MB in `clang++` 23, and 34 MB in `g++-16` when the array is changed through a reference.
2027-01-01: Three changes were kept, tried on copies of four headers.
Building the tree in place when the effect is `result` takes the sum of 96 terms from 5.92 to 0.90 GB, and makes the growth linear: 1024 terms take 3.19 GB.
It still visits every leaf and reports the leftmost error, which a test requires.
Replacing the array of names in scope, which is made for every core node, by a walk up the parent links takes 1024 terms to 2.72 GB.
A plain loop that compares lengths first, in place of `std::ranges::find_if` in the symbol table, takes 1024 terms to 2.53 GB and a nest of 64 bindings from 1.31 to 0.95 GB, because GCC spends 3.8 KB for each element that `find_if` looks at and 0.3 KB in the loop.
Taking sink parameters by reference in `result`, `static_vector` and `tagged_tree`, and looking up an operator once for each node in the macro expander, gained at most four per cent and were dropped.
With the three changes and `-fconstexpr-ops-limit` raised, a sum of 4096 terms, which is 8191 core nodes, takes 8.7 GB and 61 seconds; 1024 terms with a conditional at each join take 7.9 GB, and 1024 small forms in nested `progn`s take 3.5 GB.
Larger sizes were not run, because a compile predicted to need more than 10 GB was not allowed; at the measured 0.67 MB for each datum node a sum would reach 12 GB at about 5700 terms.
A nest of bindings reaches 126, where the symbol table's capacity of 384 stops it and not memory, and needs `-fconstexpr-depth` raised somewhere between 64 and 96.
The tests of the foundation, the symbol table, the reader, the core tree, the elaborator, the macro expander, the machine, the printer and the sender back end, the conformance corpus at run time and nine of its compile-time slices, and the core tests of [first-order-core](#first-order-core) pass against the changed copies on `g++-16` in `Debug`.
The other compile-time slices were not run, and the tests were not run in `Asan` or with `g++-17`, where only the generated programs were measured and gave the same memory.
Four slices of the conformance corpus were compiled both ways, and their memory falls from between 3.6 and 5.2 GB to between 1.4 and 1.8 GB.
2027-01-01: Review of [front-end-memory](#front-end-memory).
Nothing it found refutes the approach: the growth with the square of the program was in the project's own code, and the cost that only the compiler can change grows in proportion to the program.
Run again after the stage was handed back, on `g++-16`: the sum of 96 terms takes 5.91 GB to read and elaborate as the front end stands and 0.72 GB with the three changes, where the stage recorded 0.78, and the sum of 1024 terms takes 2.52 GB with them.
The changes are a patch to four headers, `tagged_tree.hpp` and `tagged_tree_instances.hpp` in the foundation, `symbol_table.hpp`, and `elaborate.hpp`.
The patch applies to `main` at `79c8e39` and is not in this branch, because the exploration does not change the front end.
Whether it lands is the decision left open above, and the order proposed is the change to `traverse` alone, then the symbol search, then the scope walk in `classify_references`, which is the largest edit.
The program that shows GCC keeping the copies is short, so it is recorded here.
Compiled with `-DN=4000`, and with `-fconstexpr-ops-limit` and `-fconstexpr-loop-limit` raised, it took 704 MB on `g++-16` when run again.

```cpp
struct array { int a[N]{}; };
constexpr array step(array x, int i) { x.a[i] = i + 1; return x; }
constexpr int run() {
    array x;
    for (int i = 0; i < N; ++i) { x = step(x, i); }
    return x.a[N - 1];
}
static_assert(run() == N);
```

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
**Amended 2027-01-01, after [first-order-core](#first-order-core).** The Catch2 discovery file of a test target is shared by the configurations and names the binary that linked last, so `ctest -C Asan` runs the `Debug` binary when `Debug` linked last.
A leg's `ctest` therefore runs straight after that leg links, and a stage that verifies from a warm build also runs each test binary directly from its configuration's directory.
A stage that supports more of the corpus checks the entries at runtime and keeps a `static_assert` for its small programs and one slice of the corpus, because 32 entries in a `static_assert` take two minutes and 2.2 GB to compile in `Debug`.
**Amended 2027-01-01, after [front-end-memory](#front-end-memory).** A constant evaluation that exceeds `-fconstexpr-ops-limit` takes more compiler memory than one that succeeds, at least 2.7 times as much in the case measured.
So a compile that runs out of memory at default limits is compiled again with the limit raised, still under the memory limit, before its size is recorded as a limit of memory.

The stages, in reading order:

1. [reflected-sender-zero](#reflected-sender-zero)
2. [linear-encoding](#linear-encoding)
3. [first-order-core](#first-order-core)
4. [erased-sender](#erased-sender)
5. [cps-conversion](#cps-conversion)
6. [front-end-memory](#front-end-memory)
7. [calls-and-frames](#calls-and-frames)
8. [bounded-stack](#bounded-stack)
9. [exits-and-handlers](#exits-and-handlers)
10. [host-senders](#host-senders)
11. [cost-at-scale](#cost-at-scale)

[linear-encoding](#linear-encoding) was inserted on 2026-12-31, after the first stage's measurements.
[erased-sender](#erased-sender) and [cps-conversion](#cps-conversion) were inserted the same day, after the ruling on what counts as compiled to senders.
[front-end-memory](#front-end-memory) was inserted on 2027-01-01, after [first-order-core](#first-order-core) found that the front end stops at 122 terms, where the encoding was measured up to 1024.
It changes nothing the other stages build on, so it runs beside them.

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
**Amended 2027-01-01, after [first-order-core](#first-order-core).** With the line between trivial and serious terms that [first-order-core](#first-order-core) draws by default, a first-order program has no serious term and its form is one block that returns.
The conversion takes which terms are serious as a parameter, as the single planner takes `cut`, and the tests of continuations, joins and marks use the setting where a builtin that can signal is serious.
The two encoders and the form's evaluator check the supported corpus entries at runtime instead of in a `static_assert` for each entry.
**Exit.** The corpus entries that [first-order-core](#first-order-core) supports agree with the machine through the two passes.
The conversion has tests that involve no sender.
Its costs are measured against the single planner of [first-order-core](#first-order-core).

### front-end-memory

**Answers.** [front-end-cost](#front-end-cost).
**Build.** Nothing under `src/smd/cl/` or `src/smd/kit/`.
Measure compiler memory against program size for the reader, the macro expander and the elaborator separately, and against the capacities of the arenas with the program held fixed.
Measure what one copy of a large object costs during constant evaluation on each compiler, and which constructs make a copy.
Try each candidate change on a copy of the headers outside the repository and measure the same programs.
**Exit.** The growth is attributed to named causes, each with a measurement that isolates it.
Each cause that the front end can remove has a change that was tried on a copy, with its measured effect and the largest program it allows.
The stage ends with a proposal for `main`, where a change to the front end lands by itself because it does not depend on the exploration, and with a reproducer for anything that only a change to the compiler would fix.

### calls-and-frames

**Answers.** [calls-and-recursion](#calls-and-recursion), [lexical-environment](#lexical-environment).
**Build.** `defun`, recursion, closures and `funcall`, with a function body as a sender behind the facade of [erased-sender](#erased-sender), from the form of [cps-conversion](#cps-conversion).
**Amended 2026-12-31, after [linear-encoding](#linear-encoding).** Every name inside a program contains the type of the receiver the program was connected to, so a body is instantiated again for each caller.
The receiver a function returns to is erased for that reason as well as for recursion.
**Amended 2026-12-31, after [erased-sender](#erased-sender).** The facade's tests use only `int`.
In a probe with `cl::eval::value` GCC warns at `-O0`, at each of the facade's two tail calls, that the address of the parameter may escape, so the stage either leaves the value in the frame or shows the warning to be false and silences it at those two calls.
The stage says whether any value a compiled program passes is not trivially copyable, because the facade completes with such a value by a plain call and the stack is then not bounded.
It builds what [erased-sender](#erased-sender) reasoned about and did not build: a `defun` called by a name that is looked up at the call, and a compiled program that fails through the facade's error channel.
**Amended 2027-01-01, after [cps-conversion](#cps-conversion).** The frame of a body holds the names that are live and not the names in scope, and the layout's sets of live names are what a closure captures and what a call keeps for its continuation.
The mark of a continuation has fired only on a form built by hand, so this stage extends `required_entries` to every term that holds a continuation and tests the mark on programs converted from source.
The form allows a continuation several parameters and both encoders accept one, which a function of two arguments does not fit.
A variable that is assigned becomes a cell, and a read of a cell is named where the source has it; the counter closure of the exit needs that, and [cps-conversion](#cps-conversion) reasoned about it without building it.
A value is passed as a pointer into the frame, as both encoders of [cps-conversion](#cps-conversion) do.
`erased_receiver.hpp` silences `-Wmaybe-musttail-local-addr` around one call, which would also hide a real escape of an argument passed by value there, so this stage either removes the pragma or constrains that call so that no argument by value can reach it.
Agreement with the machine does not see how wide a frame is: the corpus passed while one layout used 48 places where the single planner used 6.
So where the single planner and the two passes both compile a program, a test compares the widths of their frames.
**Exit.** Recursive and mutually recursive functions and an escaping counter closure agree with the machine.
A function called from two places is instantiated once.
The conversion marks the continuation a function returns to as erased for a program from source, and the checker for the form rejects that program when the mark is removed.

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
**Amended 2027-01-01, after [cps-conversion](#cps-conversion).** Whether GCC accepts a tail call without warning depends on what it inlined into the function that makes the call.
With sanitizers at `-O3` the warning came back for locals of the error path and of a builtin's result, and went away when that work moved into functions that are not inlined.
So a program that builds cleanly is no evidence for the next one, and the stage does not count clean builds of its own tests as showing that tail calls hold at runtime.
It states what the encoder must keep out of the function that makes a tail call, and checks that rule on the functions the encoder generates and not on chosen programs.
If no such rule can be stated and checked, the loop outside the frames is the mechanism at runtime too, tail calls are left as an optimisation where the compiler accepts them, and the cost of the loop for each call is what the stage measures.
With tail calls a program without any call stopped at 96 to 158 terms in a `static_assert`, so constant evaluation uses a loop whatever is chosen for runtime.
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
**Amended 2027-01-01, after [first-order-core](#first-order-core).** The sizes asked for cannot be read from source today: the largest balanced sum that reads and elaborates within 12 GB has 122 terms.
The encoding is measured at those sizes on core trees built by hand, as [first-order-core](#first-order-core) did up to 1024 terms, and from source at the sizes the front end allows.
If a change proposed by [front-end-memory](#front-end-memory) is on `main` by then, the measurements from source are repeated with it.
**Amended 2027-01-01, after [front-end-memory](#front-end-memory).** The 122 terms were a limit of the default `-fconstexpr-ops-limit` and not of memory, so every measurement from source raises that limit and says so.
With the limit raised and the front end as it stands, 125 terms take 9.4 GB, and about 140 would reach 12 GB at the measured growth.
With the three changes that [front-end-cost](#front-end-cost) records, reading and elaborating a sum of 4096 terms, which is 8191 core nodes, takes 8.7 GB, so five thousand core nodes from source is within reach only if those changes are on `main`.
What planning and instantiating add at that size from source was not tried, and this stage measures it.
**Amended 2027-01-01, after [cps-conversion](#cps-conversion).** The two passes are measured beside the single planner at every size.
At default limits a sum of about 375 terms is the largest that runs in a `static_assert` through the two passes, against about 1450 through the planner, and the layout is what stops it.
This stage takes the layout apart, starting with its sets of live names, which are vectors that are copied and merged for each continuation, where [front-end-cost](#front-end-cost) measured a copied `std::vector` at 3.2 KB for each element.
It says whether the cost is a constant factor that a different representation removes.
**Exit.** A growth curve for each cost, and a statement of the largest program that stays inside the budget.

### Closing the exploration

The exploration closes with each question above graduated in place and one decision: proceed, proceed in a narrower shape, or stop.
The feature branch merges to `main` with that decision, whichever it is, because the playground and its measurements are worth keeping either way.
**Amended 2027-01-01, after [first-order-core](#first-order-core).** The exploration branched from `main` when the corpus had 3113 entries in 30 tables, and `main` has gained tables since.
`core_corpus.hpp` lists the tables it classifies, and its test passes without the new ones, so a merge of `main` into the feature branch has to add them to that list and classify their entries.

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
