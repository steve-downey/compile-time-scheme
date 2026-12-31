# BL-0017: four kit declarations have a lambda in a requires-clause

- **Status:** open
- **Date:** 2026-12-30
- **Origin:** the module experiment of [BL-0018](BL-0018-compile-the-pipeline-once.md), which did not compile until these were changed.
- **Frozen-tree impact:** none.

## What

Four derived operations in `src/smd/kit/foundation/` test for their fallback with a lambda written inside the `requires`-clause of the declaration:

| Site | Operation | The lambda |
| --- | --- | --- |
| `functor.hpp:67` | `derive_functor::replace` | returns the captured replacement |
| `monad.hpp:122` | `derive_monad::join` | the identity |
| `monad.hpp:155` | `derive_monad::then` | returns the captured second action |
| `traversable.hpp:57` | `derive_traversable::sequence` | the identity |

Replace each with a named function object: one identity and one constant function, in the kit.

## Why it is not done

Nothing is red.
The header build accepts all four, and only a module build diagnoses them.

## Evidence

`g++-16 (GCC) 16.2.1 20261101`, compiling a module interface that includes `<smd/cl/conformance/driver.hpp>` in its global module fragment and exports a function that uses the pipeline, with `-std=gnu++26 -fmodules`:

```txt
src/smd/kit/foundation/monad.hpp:122:20: error: ‘... derive_monad<Impl>::join(this auto:101&&, MM&&) requires ...’
    exposes TU-local entity ‘... derive_monad<Impl>::<lambda(const auto:102&)>’
src/smd/kit/foundation/monad.hpp:127:24: note: ‘...<lambda(const auto:102&)>’ has no name
    and cannot be differentiated from similar lambdas in other TUs
```

The same error is reported at each of the four sites and nowhere else in `cl`, `kit` or `fixpoint`.
With the four lambdas replaced by named function objects, in overlay copies of the three headers, the interface compiles and the importers of [BL-0018](BL-0018-compile-the-pipeline-once.md) work.

Not verified: whether the header build is well-formed as it stands.
A closure type written in a declaration and not in a body is a different type in each translation unit, which is what GCC's note says, so two units may be declaring different functions under one name.
Nothing has been seen to go wrong because of it.

## Open questions

- Do the identity and the constant function belong in `kit/foundation` under their own names, or does `std::identity` serve for the first?
- Does Clang diagnose the same four? Not tried.
- [BL-0010](BL-0010-derive-monad-fmap-captures-by-reference.md) is about a lambda in the same `derive_monad`. Are the two one change?

## Cost and risk

A few lines in three headers and their tests.
The kit is shared with `smd::forth` in the `compile-time-forth` repository, so the change reaches that repository at its next sync.
[BL-0004](BL-0004-retire-the-cl-foundation-forwarding-shims.md) is unaffected: the `cl/foundation` shims forward to these headers and do not copy them.

## Decision criteria

It is true on its own, so it can go to `main` whenever these files are next open.
It is a precondition of [BL-0018](BL-0018-compile-the-pipeline-once.md) if that item is done with a module.
