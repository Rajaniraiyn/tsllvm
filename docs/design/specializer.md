# One general specializer

Write each feature once, in the ordinary way. One mechanism specializes it against what the compiler knows, moves to build time what can be computed there, and leaves the rest for run time. This document defines that mechanism ([#1054](https://github.com/Rajaniraiyn/tsllvm/issues/1054)) and the plan for replacing the hand-written fast paths with it. It extends [value facts](value-facts.md), the [shared core](unified-core.md) and [principles](../principles.md) 2, 5, 6 and 7.

The evidence comes from two places:

- The [inventory](../../research/specialization-inventory.md) lists every bespoke fast path and fold.
- The [specialization census](../../research/measurements.md#specialization-census) (`--print specialization`) reports, for every runtime call site of the benchmarks, the corpus and the project survey, what LLVM did with it and why.

## 1. What the evidence says

**Most specialization already happens in LLVM.** The runtime is linked as bitcode into the program module before an ordinary O2 pipeline runs. The census covers 501,926 runtime call sites in 86 compiled programs. Of those, 85.4% end up inlined, 1.5% are folded or deleted, and 0.4% remain only on cold guard-miss or exception paths. 12.7% stay general.

**The rest is blocked by size, not by opacity.**

- 89% of the general sites are blocked by the inliner's cost model (`TooCostly`), 56,970 of 63,870. The callee is visible but too large at that site, or the caller has used its budget.
- 10.8% are `noinline` by design: the stack guard (6,215) and cold reporting thunks (685).
- Indirect calls and bodyless declarations do not appear at the sites the program itself makes.

The largest single entry is the literal-property inline cache (`tsllvm_rt_object_get_literal`, 77 instructions, 28,254 of 28,405 sites general). The first slice (§9) splits its hit path from the rest. That alone does not bring it under the threshold on Octane: the split entry is still `TooCostly` at all 156 Richards sites.

**What is left after inlining is the blocker for the next step.** Inlined runtime bodies leave calls behind in program code. Their effects stop LLVM from forwarding or hoisting loads:

- `str_from_wtf8`, from lazily materialized string literals.
- Indirect calls through `fn->code`.
- `init_intrinsics` and `tsllvm_rt_realm_global`, from lazy realm initialization inside property lookup.
- Allocation helpers.

Almost every remaining callee has inferred memory effects `any`. In program functions:

- LICM reports 247,544 loads that it cannot hoist "because the loop may invalidate its value", against 65,484 hoists.
- GVN reports 2.7 million clobbered loads, against 33,965 eliminations.

**LLVM's specializing passes mostly do not fire on our code.**

| Pass | Runs in our O2 pipeline | Fires on our code | Why not |
|---|---|---|---|
| Inliner | yes | 85.4% of runtime sites | size budget (§6) |
| IPSCCP | yes | constant propagation of link features and arguments | — |
| Function specialization (inside IPSCCP) | yes; `-force-specialization` produces about 20,000 clones on Richards | no clones on any benchmark | profitability thresholds: minimum function size, minimum savings, `funcspec-on-address` off. The constants it would key on (closure entry pointers, intrinsic IDs) mostly sit in memory, not in arguments |
| GlobalOpt static-constructor evaluator (`Evaluator.cpp`) | yes | never | there are no `llvm.global_ctors`; module initialization runs from `main`. The evaluator also refuses loops, executes each block at most once, and cannot call declarations |
| Loop vectorizer | yes | 1 loop of about 4,400 rejected candidates, across all three sets | calls in loop bodies (the most common reason), values used outside the loop that are not reductions, unknown trip counts. The `Float64Array` sum is rejected because the FP reduction cannot be reordered. That is correct: JavaScript addition is not associative |
| SLP vectorizer | yes | 74 trees; 162,896 candidates rejected | "not beneficial": scalar boxed code has few isomorphic operations |
| LICM, GVN | yes | partly | loads clobbered by calls with unknown effects |
| Loop unswitching, versioning LICM | trivial unswitching only | — | `simple-loop-unswitch<no-nontrivial>` at O2; LoopVersioningLICM is not in the pipeline |

So the general mechanism is mostly not a new pass. It is three changes that let the existing passes act on our code: a runtime whose hot paths are small and whose effects are visible, facts that reach IR, and build-time execution for the calls that LLVM cannot fold because they loop, allocate or format.

## 2. The four parts

### 2.1 Transparent runtime

The runtime stays ordinary C. Every entry used from compiled code follows these rules. The census checks each of them: a rule violation shows up as a blocker class.

1. **Small hit path, out-of-line rest.** An entry is the guard plus the common case, small enough to inline at the O2 threshold. Everything else is one `noinline` function, or one `cold` function when it is a miss. `tsllvm_rt_object_get_literal` (§9) is the model. Hand-written `_fast`/`_slow`, `_hinted`, `_string` and `_wide` variants of the same operation go away. A fact passed as a constant argument, or known from the operand, selects the path after inlining.
2. **No lazy initialization on hot paths.** Realm intrinsics, native method materialization and literal strings are initialized at build time, or once at startup through a path LLVM can see as dominating:
   - Realm intrinsics and native method materialization (`init_function`, `materialize_native`) need one of those two treatments.
   - Literal strings use static `tsstr` storage (`STATIC_STR`) instead of `tsllvm_rt_string_lit`'s cache.

   Lazy initialization makes every property read `memory(readwrite)`.
3. **Accurate effects.** Effects are declared where LLVM cannot infer them, and checked where it can:
   - Allocation entries carry `allockind`, `allocsize` and an `alloc-family`. Collection happens only at `tsllvm_rt_heap_poll`, not inside allocation, so a fresh object is `noalias`.
   - The pending-exception slot moves behind one `cold` accessor with `memory(inaccessiblemem: readwrite)`. Helpers that can only throw then stop clobbering arbitrary memory.
   - Pure numeric helpers keep `const`/`pure`.
   - Each attribute is derived by LLVM's `function-attrs` on the runtime bitcode at build time and diffed against the manifest. A declared attribute that inference contradicts fails the runtime build.
4. **No opaque dispatch where identity is known.** Calls through `fn->code` and `frame->resume` become a compare against the expected entry followed by a direct call (`!callees` when there are several). The indirect call remains on the miss edge.
5. **Bitcode for every dependency on the path.** This is already the [roadmap rule](roadmap.md#rules-that-apply-to-every-item).

### 2.2 Facts as IR

Facts the front end or backend proves reach LLVM in a form the ordinary passes consume. Each form has a check mode (§4).

| Fact | IR form | Consumed by |
|---|---|---|
| Constant value | constant operand or constant global | inliner, IPSCCP, InstCombine |
| Representation tag (Number, String, int32) | `llvm.assume` on the tag bits after the dominating guard; `range` on unboxed i32 | InstCombine and SimplifyCFG fold the tag switch in inlined entries |
| Callee identity | direct call, or a guarded direct call with `!callees` | inliner |
| Shape and slot | `llvm.assume` on the shape word after a shape guard; constant slot offsets | GVN, LICM |
| Immutability (frozen, stable own data) | `!invariant.load` on permanently read-only storage only | GVN, LICM |
| Non-aliasing of fresh objects | allocator attributes, `noalias` returns | SROA, DSE, GVN |
| No throw or no reentry on a region | `memory(...)`, `nofree`, `nosync` on proven callees | LICM, vectorizers |
| Hints (TypeScript, profiles) | nominate a guard; never an `assume` without the guard | as above, on the guarded edge |

The [value facts LLVM contract table](value-facts.md#3-llvm-contracts) gives the proof each form requires. This document adds one rule: a fact is emitted once, in IR, and never as a choice of a different runtime entry.

### 2.3 Build-time execution

A call whose callee is pure, whose arguments are build-time constants, and whose callee identity is proven or guarded, is executed during compilation. It runs the program's own runtime code. The result is embedded as data. This replaces three separate evaluators: `tsllvm_const_eval`, `tsllvm_math_const_eval` and `tsllvm_console_format`. All three are host-compiled copies of the runtime, with 58 `TSLLVM_CONSOLE_COMPILER` guards. It also replaces the per-built-in fold lists and the hand ports of runtime logic: JSON literal folding, Intl option compilers, constant `JSON.parse`.

**Engine.** There are three candidates. Only the third is general.

| Engine | Can run | Cannot run | Verdict |
|---|---|---|---|
| LLVM constant folding and the GlobalOpt `Evaluator` | straight-line code over constants, recognized libcalls | loops, recursion (each block evaluated at most once), calls to declarations, `invoke`, `unreachable` ([source](https://github.com/llvm/llvm-project/blob/main/llvm/lib/Transforms/Utils/Evaluator.cpp)) | Keep as is. It already runs and covers the trivial cases after inlining |
| Host-compiled runtime (today's `tsllvm_*_const_eval`) | anything compiled into the compiler | not the bitcode the program links; host semantics; a second build of the runtime | Delete once ORC covers it |
| ORC JIT of the linked runtime bitcode in a bounded child process | the program's exact runtime code, loops, allocation, string formatting | host calls, by construction (below); cross-target layouts | Adopt |

**How the ORC engine is bounded.**

- **Inputs.** It runs after the runtime is linked and before optimization. It takes a clone of the callee and its transitive callees from the linked module.
- **No host access.** Every declaration that is not runtime bitcode is replaced by a trap stub: libc I/O, `getenv`, clocks, `write`, ICU and every other host provider. Reaching one aborts the evaluation, and the call stays residual. Determinism therefore holds by construction rather than by annotation. Clocks, locale, randomness, I/O and environment are only reachable through declarations.
- **Fuel and memory.** A fuel counter is decremented at every loop latch and function entry. The default is 10⁷ steps per call, and exhaustion aborts. The process has an `RLIMIT_AS` of 256 MiB and a wall-clock limit.
- **Process isolation.** The JIT runs in a forked child of the compiler, so a crash in evaluated code cannot take down the build.
- **Purity check.**
  - Statically: the callee must not write a global that exists before the call. Writes to memory allocated during the call, and reads of constant globals, are allowed.
  - Dynamically: the child snapshots all mutable runtime globals before the call and compares them after. Any difference aborts.
  - This rejects functions that only look pure, such as those that fill an inline cache, intern, or touch the pending-exception slot.
  - A throwing call is not folded. A thrown error is observable, ordered and carries a stack. It stays residual.
- **Results.**
  - A primitive (Number, Boolean, String) becomes a constant: a `.rodata` `tsstr` for strings.
  - A fresh object's identity is observable, so it is not folded. Its payload bytes can be embedded, and the call becomes allocation plus copy. This is #966's "fresh, unique" contract, for example `TextEncoder.encode`.
  - Any other heap result stays residual.

**Where it runs, and what it executes.**

- Execution happens at the dyn level, on the branch where intrinsic identity holds. That is the same place Math folding runs today.
- It executes the C entry the compiled call would reach (`MATH_ENTRY`, `BUILTIN_ENTRY` or an operator entry) with the boxed constant arguments.
- Arguments are primitives only. An object argument could reach user code through `ToPrimitive`, getters or proxies, so it disqualifies the call.

**Redefinable built-ins (principle 2).** Execution substitutes the result only on the success edge of the identity check that the call site already has: a watchpoint cell, or closed-world proof that nothing writes the binding. A replaced `String.prototype.padStart` fails the check at run time, and the residual call runs normally.

- The lookup and the guard are not moved.
- Argument evaluation and its effects are not moved, and are evaluated first.

Only the call is replaced. A redefinition during argument evaluation is still seen, because the guard is evaluated after the arguments. That is the order the [shared core](unified-core.md#3-predicates-guard-native-specializations) already requires.

**Cross-compilation.** The linked bitcode carries the target's data layout. ORC can only run it on a host with the same triple family, endianness and pointer width. The value encodings (NaN-box and JSC) are fixed by the bitcode, not by the host. When host and target differ (macOS to Linux aarch64, x86-64 to aarch64):

1. Build-time execution is off and those calls stay residual. The output is correct but slower. The census reports how many sites this affected.
2. LLVM's own constant folding still runs. It uses host libm for some libcalls ([LLVM's FIXME](https://github.com/llvm/llvm-project/blob/main/llvm/lib/Analysis/ConstantFolding.cpp)). The runtime builds without `-fno-builtin`, so `pow(c, c)` and similar can fold with the host library. This is an existing soundness gap: fdlibm is bit-identical, but `pow` goes through platform `pow`. The fix is `-fno-builtin-pow` (and siblings) on the runtime, or routing `pow` through bitcode. The first migration step makes this change.

A cross build never runs target code on the host under emulation. Rust's const evaluator interprets MIR with the target's layout ([rustc dev guide](https://rustc-dev-guide.rust-lang.org/const-eval/interpret.html)). The equivalent for us would be an IR interpreter with target layout. It is rejected: it would be a second implementation of the runtime's semantics, which this design exists to remove.

**Scope.** Execution is per call. It is not a heap snapshot of module initialization. The image approach was measured and dropped for small graphs ([module-init image](../../research/measurements.md#immutable-module-init-string-image)). #971 re-lands it only above a threshold, and its strings come from this same engine.

### 2.4 Guarded residualization

Where a fact is likely but not proven, the specialized code runs under a guard, and the general code stays on the miss edge.

- **Guards.** The guard is the existing watchpoint cell, tag compare or shape compare, with 2000:1 branch weights. A miss continues in compiled general code (principle 3), never in a slower path than the erased program (principle 6).
- **Facts after the guard.** On the success edge the fact is emitted as IR (§2.2), so the inlined general code folds to the specialized code. No hand-written specialized copy is needed.
- **Where guards go.** At function entry or in a loop preheader, so that a guard covers a loop. This needs the loop-versioning half of F.12 for typed and dense arrays. Non-trivial unswitching is off at O2. We add `LoopVersioningLICMPass` or a guard-hoisting step for the specific case of one dominating shape or kind guard. A general unswitch threshold is not raised.
- **Cloning.** Function specialization stays LLVM's (`IPSCCP` with function specialization). Its candidates appear once the constants it needs become arguments, for example closure entries passed as direct callees. The thresholds stay as LLVM sets them until a measurement shows a gain; `funcspec-on-address` is one such test.
- **What is not built.** No new tier and no specializer pass of our own. The front end and backend choose where a guard goes, and LLVM does the rest.

## 3. Purity and determinism rules

A call is eligible for build-time execution only if all of these hold:

1. **Identity.** The callee is a runtime entry reached on the success edge of an identity guard, or under closed-world proof (principle 2).
2. **Arguments.** Every argument is a primitive constant.
3. **Effects.**
   - No host call is reached.
   - No pre-existing mutable global is written; the dynamic comparison checks this.
   - No pre-existing heap object is written.
   - The fuel and memory budgets are not exceeded.
4. **Result.** The call returns normally with a primitive, or with a fresh object whose payload can be copied under the fresh-object contract.
5. **Hidden inputs.** The result does not depend on a host or configuration value that the program can change before the call:
   - The Intl locale profile is a compiler input (`-C intl-locales`) and is part of the cache key.
   - The time zone and the current date are host calls, so they trap.

This matches what other systems settled on. Julia folds a call at compile time only when its effects are `:foldable`. That requires `:consistent`, which excludes returning a fresh mutable object ([Base.@assume_effects](https://github.com/JuliaLang/julia/blob/master/base/expr.jl)). Zig rejects comptime calls to extern functions ([language reference](https://ziglang.org/documentation/master/)).

We infer and check effects. We do not trust annotations. Prepack trusted the user not to mutate state after global code finished and did not check it ([README](https://github.com/facebookarchive/prepack)). Comments such as `@__PURE__` (#965) can raise a budget. They never license a fold.

## 4. Checking facts (`llvm-facts=check`)

`-C llvm-facts=check` already turns the decoded-String `nonnull` and alignment facts into traps ([value facts §3](value-facts.md#3-llvm-contracts)). Every fact form in §2.2 gets the same treatment:

- An `llvm.assume(c)` becomes `br c, ok, trap`.
- A `range` becomes a compare and a trap.
- An `!invariant.load` becomes a reload and compare at the next use.
- An allocator `noalias` gets a debug-heap check that the returned block is fresh.
- A build-time-executed result is re-executed at run time and compared. This catches an impure callee that the dynamic check missed. It is a check build only.

The difftest matrix runs with hints off, on and lie (principle 5). A CI job adds `llvm-facts=check` on the corpus.

## 5. Budgets

| Budget | Default | Why | Measured by |
|---|---|---|---|
| Inline threshold | LLVM O2 (225) | Raising it globally costs size; the rules in §2.1 shrink callees instead | census `TooCostly` share |
| Build-time execution fuel | 10⁷ steps per call | Zig's default of 1000 backward branches is too small for string formatting; Rust uses a lint instead of a hard limit | aborted-fuel count in the census |
| Build-time execution memory | 256 MiB per child; 64 KiB per embedded result | keeps `.rodata` growth bounded | size check |
| Build-time execution time | 5% of the build's LLVM phase, then stop | compile time first | `--time-phases` |
| Clones (function specialization) | LLVM defaults (`funcspec-max-clones` 3, growth 3×) | — | census |
| Guards per loop | 1 hoisted guard per loop nest | principle 6 bounds the cost of a lying hint to one check | `ci:bench` typed gate |
| Executable size | within the size check (+1% on the suite) | — | `size:check` |
| Compile time | corpus compile time within +5% of main per step | — | census JSON `compileMs` and the bench job |

## 6. Why so much is `TooCostly`, and what we do about it

The inliner's reason covers two cases. In the first, the callee is large: `object_get_literal`, `object_get`, `construct` and `array_method`. The fix is rule 1: split the entry.

In the second, the callee is small but the caller is huge: `tsllvm_rt_truthy` at 23 instructions and `stack_leave` at 27 are `TooCostly` at 5,360 and 4,646 sites, mostly in survey programs. A 23-instruction callee is under the threshold on its own, so these sites point to callers that have exhausted their budget. The census does not yet record the caller's size, so the next census change adds it before acting. If large module-scope functions of bundles are confirmed as the callers, raising the threshold does not fix this. The fix is in the front end: split module initialization into functions of bounded size so that each gets its own inlining budget.

## 7. Related systems: what we take and reject

| System | Takes | Rejects |
|---|---|---|
| Truffle/Graal partial evaluation (first Futamura projection) | Explicit boundaries: "all code that was not explicitly designed for PE should be behind a PE boundary" ([PLDI 2017](https://chrisseaton.com/rubytruffle/pldi17-truffle/pldi17-truffle.pdf)). Our `noinline` slow functions are those boundaries. The slow path is a control-flow sink | speculation with deoptimization to an interpreter; there is no interpreter (principle 3) |
| Prepack | the lesson that the environment model is the soundness problem: Prepack does not model Node or the browser out of the box, and its optimized functions assume, unchecked, that no state changes after global code finishes ([repo](https://github.com/facebookarchive/prepack)). Host interaction must stop evaluation | heap serialization back to source; user-asserted environment facts. The project is archived; the README says the team "temporarily set down work". No post-mortem gives the reason |
| Zig comptime | a deterministic fuel unit and a clear stop ([langref](https://ziglang.org/documentation/master/)) | making evaluation failure a compile error; ours falls back silently, because evaluation is speculative |
| Rust const eval and Miri | evaluation uses target layout, "not the host" ([dev guide](https://rustc-dev-guide.rust-lang.org/const-eval/interpret.html)); pointers carry provenance | a separate interpreter (§2.3, cross-compilation) |
| LLVM Evaluator, ConstantFolding, FunctionSpecialization | use them as they are; split our code so they apply | relying on the Evaluator for loops; host-libm folding of `pow` (§2.3) |
| GraalVM native-image build-time initialization | proof-gated, per-class safety ("transitively calls into native code" makes a class unsafe) ([docs](https://www.graalvm.org/latest/reference-manual/native-image/optimizations-and-performance/ClassInitialization/)); run-time initialization by default since 19.0, "to improve user experience": no substitutions to write and no unsupported instances ending up in the image heap ([19.0 notes](https://www.graalvm.org/release-notes/19_0/)) | whole-heap snapshots by default |
| Julia specialization and effects | inferred effect lattice as the gate (`:foldable`); no specialization on arguments only passed through | user-asserted effects as proof ("causes undefined behavior" when wrong) |
| Static Hermes | checked casts at typed and untyped edges as guards ([README](https://raw.githubusercontent.com/facebook/hermes/static_h/README.md)) | changing JS semantics to make types sound |
| V8 protectors, JSC watchpoints | one cell per lookup chain as the guard for built-in folding ([protectors.h](https://raw.githubusercontent.com/v8/v8/main/src/execution/protectors.h), [JSC](https://webkit.org/blog/10308/speculation-in-javascriptcore/)). This is already our watchpoint design | — |

## 8. Honest limits

- **Sites stay general even after full transparency.** Polymorphic property access, `eval` and `Function` source that is not constant, and megamorphic calls stay general. The census will keep showing them. The goal is that their blocker is "truly dynamic", not "opaque" or "too big".
- **Layout choices are not reachable by LLVM.** Unboxed storage, native cells and captures by value (inventory class L, 587 lines) stay as producers of facts.
- **Reachability and link demand are a separate mechanism.** That mechanism is a build-time realm snapshot plus property-level dead-code elimination (inventory class R, 1,650 lines). This document does not replace it.
- **Staged compilation is not a fast path.** AOT `eval`, the `Function` constructor and RegExp literals are the only implementation (class O). They stay.
- **Build-time execution is host-bound.** Cross builds do not get it.
- **FP vectorization of sums is forbidden.** Reductions over `+` cannot be reordered, so they stay scalar. Only loops without such reductions, such as fills, copies, maps and int32 reductions, can vectorize.
- **The 80% console goal (#1050) is unproven.** It depends on how many console arguments are proven primitives. The census will report it before anything is promised.

## 9. Migration plan

Each step deletes named code, has a gate measured in CI, and is reverted if the gate fails. Steps 1 to 4 are independent of each other.

The census itself is part of every step. A PR that adds a runtime general path reports its census rows ("Compile time first").

| Step | Change | Deletes | Gate |
|---|---|---|---|
| 0 | `--print specialization` census and inventory (#1055) | — | tables in measurements |
| 1 | Literal-property reads: hit path split from the rest; hint as a constant argument (#1056) | `tsllvm_rt_object_get_hinted` entry, manifest row and backend branch | `ci:bench` paired and typed gates, size, Test262 |
| 2 | Same rule for `object_set_literal`, `array_method`/`array_invoke`, `construct`, `stable_own_data`, `regexp_push`, `object_get` | the `_number_key`/`_i32_key`/`elements_hinted` variants, once a range or kind fact selects the path (`dense_access.c` 67 lines, `element_hints.c` 21, the ObjectLowering selection 66) | same, plus the census general share down |
| 3 | Eager realm initialization and static literal strings | `tsllvm_rt_string_lit` lazy caches; `init_function`/`materialize_native` on the lookup path | startup (`hot-startup`) and size gates; residual `str_from_wtf8`/`init_intrinsics` near 0 |
| 4 | Allocator attributes and the exception accessor (§2.1 rule 3); `-fno-builtin-pow` | — | LICM "may invalidate" count down; bench gate |
| 5 | ORC build-time execution engine, with the purity and fuel checks | `tsllvm_const_eval`, `tsllvm_math_const_eval`, `tsllvm_console_compiler.c` (142 lines), the 58 `TSLLVM_CONSOLE_COMPILER` guards, the heap shim (37), the `MathFolding.inc`/`DynOps.cpp` folders (83) | identical FileCheck on the Math and operator tests; Test262; compile time within budget |
| 6 | #966 families through step 5 (String, Number, TextEncoder, Buffer) | no list; the fold contract is the purity rule | #966 fixtures; bench row |
| 7 | Console formatting (#1050): the formatter split into a pure prefix and a write, executed at build time for constants. Proven shapes are inlined with kind facts | `ConsoleLowering.inc` preformatting (60), `console_one` (38 runtime + 11 backend), registry console switch (90) | #1050 fixtures, including redefined `console.log`, `inspect.custom` and getters |
| 8 | Front-end folds replaced by build-time execution: JSON literal folds (188), Intl option compilers (about 2,200 front end + 830 backend), `BigInt` literals, `typeof` tables | the listed files | Intl and JSON fixtures; size |
| 9 | Hand-fused loops replaced by guarded residualization plus loop versioning: generator fusion (218), `binary_loops` (202), `f64_span` | the listed files | FileCheck on vector IR for typed and packed loops; bench rows against Node |
| 10 | Typed-hint clones replaced by function specialization on a representation guard: `hinted_entries` (157), `type_hints` subtraction (60) | the listed files | principle 6 typed gate |

The #1054 deletion gate, half of class S by lines (about 4,800 lines), is reached at step 8. Steps 9 and 10 depend on loop versioning (F.12), which does not exist yet.
