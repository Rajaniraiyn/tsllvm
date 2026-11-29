> **Superseded in part.** This file was compiled from web search and documentation. Where it conflicts with `research/verified/`, which was checked against code, commits, PR diffs and the full text of papers, the verified file wins. See "Corrections" in each verified report.

# 01 — LLVM & MLIR features relevant to tsllvm (2020 → Nov 2026)

Scope: the parts of upstream LLVM/MLIR a dynamic-language AOT+JIT compiler would build on. This covers GC support, deoptimization, calling conventions, coroutines, ORC/JITLink, profile-driven AOT, MLIR infrastructure, and new IR semantics.
Research date: 2026-11-29. Latest release: **LLVM 23.1.x** (23.1.0 on 2026-08-25, 23.1.1 on 2026-09-08). `main` is **24.0.0git**.
Primary sources were read directly where possible: the doc sources under `llvm.org/docs/_sources/*.md.txt` and the release-notes sources for 15.0.0 through 23.1.0 and main. Anything not confirmed against a primary source is marked **UNVERIFIED**.

Status legend: **stable** (supported, documented, compat expected) · **experimental** (in tree, `llvm.experimental.*` or documented as experimental, no compat guarantee) · **proposed** (RFC / PR not merged) · **removed/deprecated**.

---

## 0. Release timeline cheat-sheet (items relevant to us)

| Release | Date | Relevant items |
|---|---|---|
| 15 | Sep 2022 | Opaque pointers become default. `llvm.experimental.vector.*` renamed. https://releases.llvm.org/15.0.0/docs/ReleaseNotes.html |
| 16 | Mar 2023 | Function Specialization integrated into IPSCCP. Initial JITLink LoongArch. https://releases.llvm.org/16.0.0/docs/ReleaseNotes.html |
| 17 | Sep 2023 | Typed pointers removed entirely. Experimental convergence-control intrinsics. `preserve_all` on AArch64. PPC64LE JITLink. https://releases.llvm.org/17.0.1/docs/ReleaseNotes.html |
| 18 | Mar 2024 | LLJIT defaults to JITLink on 64-bit ELFv2 (PPC). https://releases.llvm.org/18.1.0/docs/ReleaseNotes.html |
| 19 | Sep 2024 | `nusw`/`nuw` flags on GEP. `llvm.coro.await.suspend.*` (PR #79712). `[[clang::coro_await_elidable]]` and the `coro_elide_safe` call attribute. `preserve_none` (Clang 19). https://releases.llvm.org/19.1.0/docs/ReleaseNotes.html |
| 20 | Mar 2025 | `llvm.experimental.stepvector` → `llvm.stepvector`. Wasm: new EH default. https://releases.llvm.org/20.1.0/docs/ReleaseNotes.html |
| 21 | Aug/Sep 2025 | `nocapture` replaced by **`captures(...)`** with provenance granularity. XCOFF JITLink skeleton. https://releases.llvm.org/21.1.0/docs/ReleaseNotes.html |
| 22 | Feb 2026 | **`ptrtoaddr`** instruction (address without capturing provenance, PR #125687). https://releases.llvm.org/22.1.0/docs/ReleaseNotes.html |
| 23 | Aug 2026 | **Byte type `bN`** in IR (LangRef "Byte Type"). Null-pointer bit pattern per address space in DataLayout (`z`/`o`). Wasm reftypes become `target("wasm.externref")`. Switch-resume coroutine resume/destroy use `ccc`. `noipa` attribute. Hexagon JITLink. https://releases.llvm.org/23.1.0/docs/ReleaseNotes.html |
| main (24) | — | **IRBuilder::CreateGEP now emits ptradd-style `getelementptr i8`**. `bitinsert`/`bitextract` on byte types. `llvm.strip.invariant.group` removed. **ClangIR built by default when clang is enabled**. https://llvm.org/docs/ReleaseNotes.html |

---

## 1. GC support and pointer semantics

### 1.1 `gc.statepoint` / `gc.relocate` / `gc.result` + RewriteStatepointsForGC — **experimental, but production-proven**
- **What it is:** `llvm.experimental.gc.statepoint` wraps a call. Live GC refs go in a `"gc-live"` operand bundle, deopt state in a `"deopt"` bundle. Each `gc.relocate` returns the possibly-moved SSA value for one live ref, and `gc.result` returns the call's result. Lowering emits a **StackMap** record (same format as §2) per safepoint.
- **Passes:**
  - `RewriteStatepointsForGC` (RS4GC) converts the "abstract machine model" into explicit statepoints. It works on pointers in a non-integral address space (conventionally `addrspace(1)`), for strategies with `UseRS4GC`.
  - `PlaceSafepoints` inserts polls at function entry and loop backedges, calling a user-provided `gc.safepoint_poll`.
  - Helper intrinsics are `llvm.experimental.gc.get.pointer.base` and `.offset`.
  - Source: https://llvm.org/docs/Statepoints.html
- **Status (doc text, current main):** "well proven with commercial java implementation with a fully relocating collector having shipped using them … still listed as 'experimental' to indicate that no forward or backward compatibility guarantees are offered across versions."
  - Built-in strategies are `statepoint-example` and `coreclr`.
  - **Only AArch64 and X86_64** are supported.
- **Known holes (doc "Limitations and Half Baked Ideas"):**
  - Relocations along exceptional edges are "currently broken in ToT".
  - GC transitions are incomplete.
  - Allocas in the GC list are poorly exercised.
  - Lowering quality is "somewhat poor" and the IR size overhead is large.
  - Mixing references and raw pointers is unresolved.
  - The verifier does not check the relocation invariant.
- **Users:**
  - Azul Falcon is the commercial Java JIT the doc refers to. That identification is widely known but **UNVERIFIED** in the doc itself.
  - The `coreclr` strategy exists for .NET. https://llvm.org/docs/GarbageCollection.html
  - I found no 2025–2026 RFC to redesign statepoints. The mechanism is effectively in maintenance mode.
- **Relevance:** This is the only upstream path for precise, *relocating* GC with LLVM-optimized code. For tsllvm's "minimise tracing GC" goal, the cycle collector can be non-moving. Then the simpler "Simplifications for Non-Relocating GCs" mode applies, where gc-live gives only a root set and no relocation is needed.

### 1.2 `gcroot` / shadow stack — **stable-legacy**
- `llvm.gcroot` + `gc "shadow-stack"`. The doc calls it "mostly of historical interest … with one exception — its implementation of shadow stacks has been used successfully by a number of language frontends and is still supported." https://llvm.org/docs/Statepoints.html
- `llvm.gcread`/`llvm.gcwrite` barrier hooks and the `erlang`/`ocaml` strategies are still documented. https://llvm.org/docs/GarbageCollection.html
- **Relevance:** A shadow stack is portable to every target, including Wasm and 32-bit, and is trivially correct. It is also slow, because it spills roots on every call and defeats register allocation for refs. It is good as a bring-up / Wasm fallback.

### 1.3 The Julia model (out-of-tree, the main alternative to statepoints)
- Julia doesn't use statepoints. It marks GC-tracked pointers with custom non-integral addrspaces (10–13) and runs its own `LateGCLowering` pass, which does dataflow to minimise live roots at safepoints and writes a GC frame. `FinalGCLowering` and `RemoveNI` then strip the non-integral addrspaces before codegen. https://docs.julialang.org/en/v1/devdocs/llvm-passes/
- gollvm also used non-integral pointers for GC: https://go.googlesource.com/gollvm/+/69a2c98b2992aff8efc4e4195b8b319a361cae97
- **Relevance:** This is the most mature non-statepoint design for a dynamic language on LLVM. It is non-moving and precise. It is a strong template for a non-moving cycle collector plus RC.

### 1.4 Non-integral pointers, split properties (LLVM 22/23) — **experimental**
- The RFC "Finer-grained non-integral pointer properties" (https://discourse.llvm.org/t/rfc-finer-grained-non-integral-pointer-properties/83176) split the old all-or-nothing `ni:` into three properties, landed as PR #105735, commit dde000a, 2025-09-23 (https://lists.llvm.org/pipermail/llvm-commits/Week-of-Mon-20250922/1738438.html):
  1. **non-address bits**, implied by index width < pointer width (e.g. AMDGPU buffer fat pointers, CHERI);
  2. **unstable representation**, DataLayout flag `u` on the `p` spec, "e.g. a pointer type used with copying garbage collection where the garbage collector could update the pointer at any time". Optimizer may not insert new `ptrtoint`/`inttoptr`; `llvm.ptrmask` restricted;
  3. **external state**, flag `e` (CHERI tag bit, or out-of-band bounds tables). `memcpy`/`memmove` must carry the external state; it is illegal to turn ptr loads/stores into int/byte loads/stores.
  - Source: LangRef "Non-Integral Pointer Type", https://llvm.org/docs/LangRef.html#nointptrtype. The LangRef still says "work in progress … experimental".
- LLVM 23 added a **null pointer representation per addrspace** (`z` = all-zeros, `o` = all-ones). https://releases.llvm.org/23.1.0/docs/ReleaseNotes.html
- **Relevance:**
  - A moving GC heap would use a `u` addrspace.
  - If GC refs are non-moving, use a plain integral addrspace, or a `ni` addrspace purely as a *marker* that RS4GC/our own pass can find (Julia's model). That keeps nearly all optimizations.

### 1.5 Provenance work: `captures(...)`, `ptrtoaddr`, byte type, ptradd — **stable (21–23) / in progress (ptradd)**
- **`captures(...)` attribute (LLVM 21)** replaces `nocapture`. It distinguishes `address` vs `provenance` vs `read_provenance` capture. https://releases.llvm.org/21.1.0/docs/ReleaseNotes.html, LangRef §captures.
  - Directly useful for our escape analysis: we can emit `captures(none)` or `captures(address)` on runtime helpers, such as hash-by-address and identity compare, so LLVM's own analyses don't treat them as escapes.
- **`ptrtoaddr` (LLVM 22)** returns the address bits without capturing provenance (PR #125687). https://releases.llvm.org/22.1.0/docs/ReleaseNotes.html
  - Ideal for identity hashing (`Map`/`WeakMap` keys, `Object.is` tricks) and pointer tagging without poisoning alias analysis.
- **Byte type `b8…bN` (LLVM 23)** — LangRef "Byte Type": "represents raw memory data in SSA registers … when it cannot be determined whether a value holds a pointer or another type at run time". Listed uses are memcpy lowering, **unions that can hold a pointer alongside a non-pointer**, and uninit data.
  - Lowered as `iN` at the MIR boundary.
  - main adds `bitinsert`/`bitextract`.
  - Sources: RFC https://discourse.llvm.org/t/rfc-add-a-new-byte-type-to-llvm-ir/89522, PR #178666, GSoC 2025 https://blog.llvm.org/posts/2025-08-29-gsoc-byte-type/, present in https://releases.llvm.org/23.1.0/docs/LangRef.html.
  - **This is the first upstream-blessed way to represent a NaN-boxed or tagged JS `Value` (pointer-or-double-or-int) in SSA without `inttoptr`/`ptrtoint` provenance laundering.** Very high relevance.
- **ptradd / GEP canonicalization:**
  - RFC: https://discourse.llvm.org/t/rfc-replacing-getelementptr-with-ptradd/68699
  - Constant-expression GEPs were canonicalized to `i8` in 2024 (PR #68882, #84341, #89872: https://lists.llvm.org/pipermail/llvm-commits/Week-of-Mon-20240422/1347730.html).
  - In main (LLVM 24): "`IRBuilder::CreateGEP()` … will now convert the GEP into a ptradd-compatible representation, using a sequence of `getelementptr i8` and `getelementptr [N x i8]`". C API `LLVMConstGEP2` is deprecated in favour of `LLVMConstPtrAdd`. https://llvm.org/docs/ReleaseNotes.html
  - A real `ptradd` instruction is still **proposed**.
  - **Relevance:** Don't rely on typed GEP structure for object-layout information. Carry shape and offset information in our own MLIR dialects or metadata instead.
- `llvm.strip.invariant.group` removed in main. `launder.invariant.group` and `!invariant.group` remain. https://llvm.org/docs/ReleaseNotes.html
  - `!invariant.group` is how to tell LLVM that a hidden-class/shape pointer loaded from an object doesn't change, as long as objects don't change shape in place. Useful for devirtualizing shape checks.

### 1.6 CHERI upstreaming — **in progress (proposed → landing)**
- RFC Aug 2025 (Anderson, Clarke, Richardson, Chisnall): https://discourse.llvm.org/t/rfc-upstream-target-support-for-cheri-enabled-architectures/87623. First patches add capability MVTs (PR #156616) and CHERI calling-convention enums (PR #156328).
- The EuroLLVM 2026 keynote (https://www.llvm.org/devmtg/2026-04/slides/keynote/keynote_anderson.pdf) described upstreaming as ongoing.
- Related RFC on external-storage pointers in `llvm.memcpy`: https://discourse.llvm.org/t/rfc-supporting-pointers-with-external-storage-in-llvm-memcpy-and-friends/89353
- **Relevance:** This is the driver behind the pointer-semantics cleanups above. It is not a direct target for us.

---

## 2. Stackmaps, patchpoints, deoptimization, guards

### 2.1 `llvm.experimental.stackmap`, `llvm.experimental.patchpoint`, `anyregcc` — **experimental (stable in practice)**
- `stackmap(i64 id, i32 shadowBytes, live...)` records the locations of live values in the `__llvm_stackmaps` section.
- `patchpoint(id, nbytes, target, nargs, args..., live...)` additionally reserves patchable nop space and makes a call.
- `anyregcc` lets patchpoint args and results live in any register. It is only meaningful with patchpoint.
- The doc says "currently experimental", with "compatibility across LLVM releases" not guaranteed.
- Sources: https://llvm.org/docs/StackMaps.html, LangRef "anyregcc".
- **Users:**
  - WebKit FTL used these historically, before replacing LLVM with B3 in 2016.
  - Statepoints reuse the same stackmap format.
  - Azul Falcon. **UNVERIFIED** for current use.
- **Relevance:** These are the building blocks for inline caches, where a patchpoint is rewritten to a direct call or load once a shape is seen. They also support OSR and deopt exit metadata. Because we are AOT-first with no interpreter, the main use is **property/call inline caches patched at runtime** and **deopt-to-generic-code metadata**.

### 2.2 `llvm.experimental.deoptimize`, `"deopt"` operand bundles — **experimental**
- The `"deopt"` bundle on any call attaches abstract VM state. It is carried into the statepoint/stackmap, and the inliner composes deopt states.
- `llvm.experimental.deoptimize` is a call that must be followed by `ret` and is lowered to a call to `__llvm_deoptimize`. LangRef: https://llvm.org/docs/LangRef.html#llvm-experimental-deoptimize-intrinsic
- **Relevance:** Deopt *needs somewhere to go*. Without an interpreter, the target must be a **less-specialized compiled version** of the same function: the AOT generic code, with materialization of the frame from the stackmap. LLVM gives the metadata only. Frame reconstruction, the "deopt to generic tier" runtime, is ours to write. This is feasible if the generic version is compiled with matching "resume points" (OSR entry blocks). That is a major design item.

### 2.3 `llvm.experimental.guard`, `llvm.experimental.widenable.condition`, GuardWidening, LoopPredication — **experimental; guard is being phased out**
- `guard(i1, ...) [ "deopt"(...) ]` is an implicit deopt-on-false.
- Upstream has moved to **widenable branches**: `br (and %c, widenable.condition()), %ok, %deopt`. `LowerWidenableCondition` turns it into `true` late. https://www.llvm.org/doxygen/LowerWidenableCondition_8cpp_source.html
- GuardWidening widens *conditions* (PR #66501, 2023: https://lists.llvm.org/pipermail/llvm-commits/Week-of-Mon-20230911/1207100.html).
- `guard` lost `willreturn` (PR #69433), and an RFC to remove `experimental.guard` was announced. https://github.com/llvm/llvm-project/pull/69433
- `guard` is still in current LangRef. The removal RFC outcome is **UNVERIFIED**.
- LoopPredication hoists range checks out of loops using widenable conditions. It is still in tree but rarely run. **UNVERIFIED**: it is not in the default O2/O3 pipeline.
- **Relevance:** Use widenable conditions, never `guard`. These passes are perfect for hoisting JS bounds and type checks out of loops, *if* the deopt target exists (§2.2). Their main sponsor (Azul) has reduced upstream activity, so expect bit-rot. **UNVERIFIED.**

---

## 3. Calling conventions and tail calls

LangRef list in main: `ccc fastcc coldcc ghccc cc11(HiPE) anyregcc preserve_mostcc preserve_allcc preserve_nonecc cxx_fast_tlscc tailcc swiftcc swifttailcc cfguard_checkcc` (https://llvm.org/docs/LangRef.html#calling-conventions).

| CC | Status | What | Users / notes |
|---|---|---|---|
| `preserve_mostcc` | stable | Callee preserves almost all GPRs. Intended for rarely-taken calls (slow paths) | ObjC runtime. main removed X5 from RISC-V list |
| `preserve_allcc` | stable | Also preserves FP/vector regs | AArch64 since 17 |
| `preserve_nonecc` | stable, x86-64 / AArch64 / LoongArch only | All GPRs caller-saved, all GPRs used for args | Clang 19 `__attribute__((preserve_none))`. CPython 3.14 tail-call interpreter, Protobuf upb (https://github.com/python/cpython/issues/128563, https://discourse.llvm.org/t/experience-with-clang-musttail/89085) |
| `tailcc` | stable | Guaranteed TCO with `tail`, callee-pop | Exposure as a Clang attribute was suggested in the 2025–26 musttail thread |
| `swifttailcc` | stable | swiftcc + guaranteed tail calls | Swift async functions |
| `ghccc` | stable | Everything in registers, no callee-saved, TCO | GHC. x86/AArch64/... |
| `musttail` marker | stable | Must be a tail call. Prototype-match rules for caller-pop CCs | Cannot work on Wasm MVP or i386 in general. Backend failures are `report_fatal_error`. rnk (Jan 2026) favors keeping strict rules and promoting callee-pop CCs like `tailcc` (thread above) |

Swift parameter attributes: `swiftself` (context register), `swifterror` (error register, special SSA rules), `swiftasync` (async-context register, R14 on x86-64 / X22 on AArch64, plus frame-pointer bit 60 marking async frames). LangRef §Parameter Attributes.

**Relevance:**
- `preserve_most` is the right ABI for runtime slow paths: IC miss handlers, allocation slow paths, write barriers, RC decrement-to-zero. Fast-path callers then keep everything in registers.
- `swiftasync` + `swifttailcc` is the proven way to do **async functions as tail-calling continuations**, without heap frames for each await when the callee completes synchronously.
- `tailcc`/`musttail` give us proper tail calls where the language spec requires or wants them. ES2015 strict-mode PTC is in the spec but unimplemented by most engines, and Lua requires proper tail calls.
- Wasm needs the tail-call proposal.

---

## 4. Coroutines

Source: https://llvm.org/docs/Coroutines.html (current main).

- **Lowerings (all stable, used in production):**
  - **Switched-resume** (`llvm.coro.id`): C++20. Single frame with a resume index, plus `resume`/`destroy` functions. In LLVM 23 these functions use `ccc` instead of `fastcc` (ABI stabilization; break on i686/MIPS O32/PPC64 ELFv1). https://releases.llvm.org/23.1.0/docs/ReleaseNotes.html
  - **Returned-continuation** (`llvm.coro.id.retcon`, `.retcon.once`): each suspend returns a continuation function pointer plus yielded values, and the frame is caller-provided buffer or dynamically allocated. Swift `yield_once` accessors use this.
  - **Async** (`llvm.coro.id.async`, `llvm.coro.suspend.async`, `llvm.coro.async.resume`, `llvm.coro.end.async`, `llvm.coro.prepare.async`): a caller-allocated "async context" and splitting into tail-calling partial functions, used with `swifttailcc`/`swiftasync`. This is Swift concurrency.
  - **Custom ABIs:** `llvm.coro.begin.custom.abi` plus ABI generators passed into `CoroSplitPass`, which lets plugins subclass Switch/Retcon/Async ABIs.
- **2024–2026 additions:**
  - `llvm.coro.await.suspend.{void,bool,handle}` (PR #79712, LLVM 19). It hides await-suspend code from pre-split optimization to fix miscompiles. https://lists.llvm.org/pipermail/cfe-commits/Week-of-Mon-20240129/545259.html
  - The `coro_elide_safe` call-site attribute and **`CoroAnnotationElide` pass** (LLVM 19/20). On a call marked `coro_elide_safe`, CoroSplit generates an `f.noalloc` ramp taking a caller frame pointer, and the pass places the callee frame inside the caller's frame. Clang exposes this as `[[clang::coro_await_elidable]]` and `[[clang::coro_await_elidable_argument]]` (PR #99282/#99285). https://lists.llvm.org/pipermail/cfe-commits/Week-of-Mon-20240902/618106.html
  - `llvm.coro.dead` (HALO lifetime-end hint), `llvm.coro.is_in_ramp`, `coro.outside.frame` metadata, `coro_only_destroy_when_complete`.
- **CoroElide limits (documented "Areas Requiring Attention"):**
  - Classic CoroElide depends on the ramp being inlined.
  - There is no elision across ABI boundaries.
  - Elision is not possible for recursive coroutines.
  - LICM across suspend has a use-after-free hazard (disabled for loops with `coro.suspend`).
  - Alignment is ignored by `coro.begin`/`coro.free`.
  - Coroutine opts are not LTO-robust.
- **Relevance:** JS `async`/`await`, generators, and async generators; Python generators and `async`; Lua coroutines.
  - JS generators/async map cleanly to switched-resume or async lowering.
  - Lua coroutines are *stackful*, since yield can cross C/non-coroutine frames, and **cannot** be modeled by LLVM coroutines in general. We need stack switching or a CPS transform for Lua.
  - `CoroAnnotationElide` is the important new tool. A frontend that knows `await f()` is immediately awaited, which JS frontends usually can, can tag the call `coro_elide_safe` and avoid heap-allocating callee frames. That shares the same philosophy as our escape analysis.

---

## 5. ORC JIT v2, JITLink, ORC runtime

Sources: https://llvm.org/docs/ORCv2.html, https://llvm.org/docs/JITLink.html.

- **LLJIT / LLLazyJIT — stable.**
  - LLJIT is the MCJIT replacement.
  - LLLazyJIT adds `CompileOnDemandLayer` and `IRPartitionLayer` for per-function lazy compilation through reentry stubs.
  - It has concurrent compilation with a thread pool.
  - It is used by clang-repl / Clang-Interpreter, Julia (JITLink path), LLDB expression eval, and Numba/llvmlite (**UNVERIFIED** for ORC vs MCJIT in current llvmlite).
- **LazyReexportsManager — stable-ish (Dec 2024).** It is a new laziness mechanism using JITLink trampolines and ORC-RT-based reentry, an alternative to `LazyCallThroughManager`. PR #118923 was reverted and relanded. https://lists.llvm.org/pipermail/llvm-commits/Week-of-Mon-20241202/1519392.html
- **ReOptimizeLayer — experimental.** This is the closest thing upstream to tiered JIT.
  - It came from GSoC 2023 (Sunho Kim), PR #67050, relanded Oct 2024. https://lists.llvm.org/pipermail/llvm-commits/Week-of-Mon-20241007/1476078.html
  - Mechanism: it wraps IR materialization units with **redirectable symbols** (`RedirectableSymbolManager`). On first emission, an `AddProfilerFunc` hook injects profiling code into the module.
  - The default policy is `reoptimizeIfCallFrequent` with a `CallCountThreshold`. Your `ReOptimizeFunc` gets the original IR and a version counter (`CurVersion`) and re-emits.
  - The old symbol is atomically redirected to the new one, with no OSR, only call-boundary switching.
  - Late 2025/2026 PR #173204 routes the reoptimize request through an ORC-runtime function `__orc_rt_reoptimize`, plus `addOrcRTLiteSupport` for in-process use without the full runtime. https://llvm.googlesource.com/llvm-project/+/01effcd82dfbd3ce880a20c335334045191f217b, https://llvm.org/doxygen/classllvm_1_1orc_1_1ReOptimizeLayer.html
  - **This is exactly the "re-specialize at the IR level" primitive tsllvm wants.**
- **Speculation — experimental / proof-of-concept.** `Speculation.h` and `llvm/examples/SpeculativeJIT` exist. The roadmap still lists it as "Further Future Work". https://llvm.org/docs/ORCv2.html#roadmap
- **Out-of-process — stable.**
  - `ExecutorProcessControl` with `SimpleRemoteEPC`, `llvm-jitlink-executor`, and shared-memory `MemoryMapper`.
  - Note: the ORCv2.rst roadmap text still says "TargetProcessControl", which is stale.
- **ORC runtime:**
  - The old runtime is in `compiler-rt/lib/orc`.
  - A **new top-level `orc-rt` runtime project** landed 2025-08-18 (PR #113499, commit ee7a6a4). It will become a superset and replace the compiler-rt one, merging OrcTargetProcess. RFC: https://discourse.llvm.org/t/rfc-move-orc-executor-support-into-top-level-project/81049, commit https://lists.llvm.org/pipermail/llvm-commits/Week-of-Mon-20250818/1707360.html
  - The ORC runtime provides platform support (MachO/ELF initializers, TLS, `jit_dlopen`) and reentry.
- **JITLink status table (doc, "as of May 2026"):**
  - x86-64: ELF Good / COFF Usable / MachO Good.
  - arm64: ELF Usable / MachO Good.
  - RISC-V ELF Good, LoongArch ELF Good, PPC64 ELF Usable, SystemZ ELF Usable.
  - arm32 / x86-32 / Hexagon ELF Basic. XCOFF Skeleton.
  - RuntimeDyld is legacy. https://llvm.org/docs/JITLink.html
- **Embedding bitcode for runtime re-specialization:**
  - `-fembed-bitcode` puts the module in `.llvmbc`.
  - `-ffat-lto-objects` (Clang 17+, `EmbedBitcodePass`) emits both object code and bitcode. **UNVERIFIED** exact version.
  - The cleaner design is our own section with **pre-optimization IR (or MLIR bytecode) per function plus a symbol map**, loaded lazily into ORC at runtime.
  - MLIR has a stable, versioned bytecode format: https://mlir.llvm.org/docs/BytecodeFormat/

**Relevance:** ORC gives us everything except policy and OSR.
- Redirectable symbols plus ReOptimizeLayer equal **call-boundary tier-up** for free.
- Out-of-process EPC lets the JIT compiler (big LLVM) live in a separate process from the AOT-compiled app (small runtime). That keeps the shipped binary small and sandboxable.
- OSR entry into a hot running loop is *not* provided. It must be built from stackmaps.

---

## 6. Profile-driven AOT as a substitute for JIT feedback

| Tech | Status | Notes / sources |
|---|---|---|
| Instrumented PGO (`-fprofile-generate/-use`, IR PGO, CSPGO) | stable | Value profiling of indirect-call targets drives ICP (indirect-call promotion). That is AOT polymorphic-inline-cache devirtualization. Memprof (heap profile) is newer |
| Sample PGO / AutoFDO | stable | perf/SPE-based. LLVM 23 BOLT supports Arm SPE profiles. https://releases.llvm.org/23.1.0/docs/ReleaseNotes.html |
| **Propeller** | stable in-tree (codegen side); profile tool is out-of-tree (google/llvm-propeller) | Basic-block sections + path cloning (`BasicBlockPathCloning`, PR #68860, 2023). In main, MachineFunctionSplitter is merged into `BasicBlockSections` with `-function-splitting=`. Propeller CFG in PGO-analysis-map is in progress (PR #163252). https://lists.llvm.org/pipermail/llvm-commits/Week-of-Mon-20231023/1231761.html, https://llvm.org/docs/ReleaseNotes.html |
| **BOLT** | stable | Post-link layout. 22 reuses original cold code. 23 adds AArch64 PAC/BTI and SPE. https://releases.llvm.org/22.1.0/docs/ReleaseNotes.html |
| **Function specialization** (`FunctionSpecializer` in IPSCCP) | stable, on by default except Os/Oz since ~LLVM 16 | Specializes on constant/function-pointer args. +9% on mcf. https://lists.llvm.org/pipermail/all-commits/Week-of-Mon-20221219/106374.html |
| **Attributor** | stable infrastructure, not in default pipeline for CPU (used by OpenMP-opt, AMDGPU) | Fixpoint IPO deducing `nocapture/captures`, `noalias`, `nofree`, heap-to-stack (`AAHeapToStack`), etc. **UNVERIFIED**: default-pipeline status for host targets has not changed |
| **MLGO** | stable for inline-for-size (release-mode model); ML regalloc *experimental* features removed Nov 2025 (PR #168252) | https://lists.llvm.org/pipermail/llvm-commits/Week-of-Mon-20251117/1778259.html, https://research.google/blog/mlgo-a-machine-learning-framework-for-compiler-optimization/ |
| Function multiversioning (`target_clones`, `target_version`, AArch64 FMV/ifunc) | stable | Only ISA-feature dispatch, not value-based |

**Relevance:**
- ICP + function specialization + PGO is how far AOT can get toward "type feedback". Record type/shape profiles in a **profiling build**, then feed them back as **our own MLIR-level specialization hints**, not just LLVM PGO counters. LLVM's PGO only sees branch/value counts after lowering.
- Propeller and BOLT are pure wins for runtime and stdlib layout.
- Our IR-level re-specialization (ORC) and our AOT "profile-guided specialization" should share one specializer, with only the profile source differing.

---

## 7. MLIR

| Component | Status | What / relevance |
|---|---|---|
| **One-Shot Bufferize** + **Ownership-Based Buffer Deallocation** (`-ownership-based-buffer-deallocation`, `bufferization.dealloc` with ownership indicators, `buffer-deallocation-simplification`, `lower-deallocations`) | stable (old `-buffer-deallocation` deprecated) | https://mlir.llvm.org/docs/OwnershipBasedBufferDeallocation/. Static ownership inference for memrefs across CFG, regions and function boundaries, with runtime ownership bits where static analysis fails. **This is the closest upstream analogue to the "ownership/RC inference" we want.** Study the algorithm; it is not reusable as-is for JS objects (memref-only, no cycles, no aliasing heap graph) |
| **async dialect** (`async.execute`, `async.await`, tokens/values; `async-to-async-runtime`, `convert-async-to-llvm` → LLVM switched-resume coroutines + a refcounted runtime with `async-runtime-ref-counting(-opt)`) | maintained but low-activity; not deprecated (not on https://mlir.llvm.org/deprecation/) | Its **automatic reference-counting passes for async values** are a small worked example of RC insertion plus optimization in MLIR. The dialect itself is designed for parallel tasks, not JS semantics |
| **IRDL** | stable-ish; `mlir-irdl-to-cpp` landed May 2025 (PR #141248) | Define dialects in IR, loadable at runtime. https://discourse.llvm.org/t/rfc-upstream-irdl-a-dialect-for-dynamic-dialects/68718, https://lists.llvm.org/pipermail/all-commits/Week-of-Mon-20250519/223682.html. Good for fast prototyping of Lua/Ruby dialects. ODS/TableGen remains the production path |
| **Transform dialect** | stable, heavily used (IREE, linalg) | Scriptable pass/rewrite schedules. Low value for dynamic-language lowering, though it could encode specialization recipes |
| **PDL / PDLL** | maintained (bug fixes in 2025, e.g. PR #172039), not deprecated | https://mlir.llvm.org/docs/PDLL/. Declarative peephole rewrites. Useful for JS-level peepholes, but C++ patterns are more common |
| **ptr dialect** | new (2024 init, PR #86860; semantics doc 2025, PR #158484) | Opaque pointers with memory spaces, outside the LLVM dialect. https://lists.llvm.org/pipermail/mlir-commits/2024-June/062988.html. **Relevant:** model GC-heap vs native pointers as separate memory spaces before LLVM |
| **ClangIR (CIR)** | upstreaming in progress; incubator being archived (Jan 2026); **built by default in main** when clang is enabled | May 2026: SingleSource 96%, MultiSource 91%, libcxx 73.6%, self-host 4.5%. https://discourse.llvm.org/t/clangir-upstream-progress-report-may-2026/90760, https://discourse.llvm.org/t/clangir-transition-plans-for-the-clangir-incubator/89583, https://llvm.org/docs/ReleaseNotes.html. Reference design for a "high-level language dialect → LLVM dialect" pipeline, with scopes, cleanups, EH and lowering-prepare passes |
| **Flang FIR/HLFIR** | stable, production | A high-level language dialect with array/descriptor semantics, upstream. Good example of a multi-level lowering pipeline |
| **Mojo** | Mojo 1.0 (Aug 11 2026); **compiler open-sourced Aug 18 2026** (Apache-2.0 w/ LLVM exceptions); community contributions from 1.1 (Sep 2026) | https://www.phoronix.com/news/Modular-Mojo-Open-Source, https://modular.com/blog/modular-26-5-mojo-1-0-is-here. It is the largest MLIR-native general-purpose language compiler. Its **ASAP destruction** (destroy at last use via static analysis, https://docs.modular.com/mojo/manual/lifecycle/death) is directly relevant to our ownership/RC inference. Its source is now readable. Lattner/Zhu 2025 DevMtg talk: https://llvm.org/devmtg/2025-10/ |
| **JSIR** (Google) | out-of-tree; **RFC to upstream into MLIR (Apr 2026)** | https://github.com/google/jsir, https://discourse.llvm.org/t/rfc-jsir-a-high-level-ir-for-javascript/90456, talk https://llvm.org/devmtg/2024-10/slides/techtalk/Tan-JSIR.pdf. An AST-faithful, region-based MLIR dialect for JS, built for analysis and deobfuscation with source round-tripping. **Directly relevant as a front-end dialect** (or as inspiration); it is not an optimization or codegen dialect |
| **Pylir** | out-of-tree, research | An AOT Python compiler in MLIR with its own GC plugins. https://github.com/Pylir/Pylir. The closest prior art to tsllvm for Python. **UNVERIFIED** whether it uses statepoints or a shadow stack |
| **Python bindings** | mature; **nanobind** (in-tree dialects ported Dec 2024, PR #119924; pybind11 removal PSA Oct 2025); **stable-ABI (abi3) option** `MLIR_ENABLE_PYTHON_STABLE_ABI` (Mar 2026, PR #183856); nanobind v3 compatibility (Aug 2026) | https://discourse.llvm.org/t/psa-removing-pybind11-support/88465, https://lists.llvm.org/pipermail/mlir-commits/2026-March/157073.html. Good enough for tooling and tests in Python; not relevant at runtime |

No upstream MLIR dialect exists for dynamic-language objects, GC references, or safepoints. MLIR's LLVM dialect exposes `garbageCollector` on `llvm.func` and coroutine intrinsics, but I found **no first-class statepoint ops** (**UNVERIFIED**). Statepoints would be introduced after translation to LLVM IR via RS4GC.

---

## 8. Other 2024–2026 items relevant to dynamic languages

- **Wasm:**
  - LLVM 23 moved reference types to target-extension types `target("wasm.externref")`/`target("wasm.funcref")`, away from addrspace 10/20 pointers. https://releases.llvm.org/23.1.0/docs/ReleaseNotes.html
  - **Wasm GC (struct/array types) is still not supported in upstream LLVM**. The last public work is Igalia's 2022 prototype (https://llvm.org/devmtg/2022-11/slides/TechTalk3-ClangClang-WebAssembly.pdf). No evidence of upstreaming was found (**UNVERIFIED** absence).
  - Wasm GC producers (Kotlin, Dart, Java/J2Wasm, OCaml) use Binaryen or their own backends.
  - Tail calls and new EH are supported in the backend.
- **Pointer tagging / memory tagging:**
  - AArch64 **TBI** lets user code keep 8 tag bits in the top byte for free. HWASan uses it.
  - Intel **LAM** (LAM_U57/U48) is supported in Linux, and HWASan's x86-64 runtime enables it via `ARCH_ENABLE_TAGGED_ADDR` when present. Otherwise it falls back to "aliasing mode". The docs still say x86 support is "limited". https://clang.llvm.org/docs/HardwareAssistedAddressSanitizerDesign.html
  - RISC-V pointer masking (Ssnpm/Smnpm/Supm) has been supported since LLVM 19. https://releases.llvm.org/19.1.0/docs/ReleaseNotes.html
  - `llvm.ptrmask` is the provenance-safe way to strip tags.
  - **Relevance:** Hardware top-byte-ignore lets tagged pointers (type tags or RC-state bits) be dereferenced without masking on AArch64. It is not portable to x86 without LAM.
- **`noipa` attribute (LLVM 23):** stops IPO from inspecting a body. Useful for runtime functions we may hot-patch or replace at JIT time, so callers don't bake in assumptions. https://releases.llvm.org/23.1.0/docs/ReleaseNotes.html
- **Call graph section** (`!callgraph` metadata, `--call-graph-section`, LLVM 23, experimental): indirect-call type identifiers. Possibly useful for runtime CFI or IC tooling.
- **LFI (Lightweight Fault Isolation) target support, x86** (LLVM 23, per https://www.phoronix.com/news/LLVM-23.1-Released): sandboxing for JIT-generated code. **UNVERIFIED** details.
- **LLVM-libc:** progressing as a full libc (overlay and full-build modes). It could be the base of a small static runtime. **UNVERIFIED** current completeness (not researched in depth).
- **`llvm.experimental.*` list in current LangRef:**
  - The non-FP ones are `gc.statepoint/relocate/result/get.pointer.base/offset`, `stackmap`, `patchpoint`, `deoptimize`, `guard`, `widenable.condition`, `convergence.*`, `noalias.scope.decl`, `memset.pattern`, `vector.compress/histogram/match/extract.last.active`, `get.vector.length`, `cttz.elts`, `vp.*`, and the `constrained.*` FP family.
  - No new GC/JIT-oriented experimental intrinsics were added 2024–2026. The pointer work happened in *types and DataLayout* (byte type, `ptrtoaddr`, `u`/`e` flags, `captures`) instead.

---

## 9. Implications for tsllvm (opinionated)

1. **Represent JS values with the new byte type, not `i64` + `inttoptr`.** From LLVM 23, a NaN-boxed or tagged `Value` in memory and in unions should be `b64`. Unbox with `bitcast`/`bitextract` (main) to `ptr addrspace(GC)` or `double`. That keeps provenance sound, so LLVM's AA and escape analyses stay correct. Use `ptrtoaddr` for identity hashing. Pin LLVM ≥ 23, and expect to track main for `bitextract`.

2. **Prefer a non-moving GC and skip `u` (unstable) pointers.** With RC + escape analysis + a non-moving cycle collector, GC refs never relocate. Use a **marker** non-integral addrspace for heap refs (Julia model, §1.3). Find roots with either a Julia-style late-lowering pass (our own, ~2–4 kLoC) or statepoints in "non-relocating" mode for stackmap root sets. Stripping the addrspace before codegen keeps nearly all LLVM optimizations. Don't build on RS4GC as a hard dependency: it is x86-64/AArch64 only, exceptional-edge relocation is broken, and it is low-activity. Keep **shadow stack** as the portable fallback (Wasm, 32-bit).

3. **Do ownership/RC inference in MLIR, not LLVM.** Use MLIR's ownership-based buffer deallocation (static ownership plus runtime ownership bits) and Mojo's ASAP destruction as templates for an `rc`/`own` analysis on our high-level dialect. Lower only the residual `retain`/`release` to LLVM, as `preserve_most` calls on slow paths, with fast paths inlined. Emit `captures(none|address)` on runtime helpers so LLVM doesn't undo our escape results.

4. **Use ORC's ReOptimizeLayer + redirectable symbols as the JIT tier.** Ship each function's pre-specialization IR (MLIR bytecode preferred) in a side section of the AOT binary. At runtime, profiling hooks (AddProfilerFunc) collect shape/type feedback, and the reoptimize callback re-runs *our* MLIR specializer and re-emits through JITLink. Switching happens at call boundaries only, which satisfies "no interpreter" trivially because the AOT generic code is always the baseline. Prefer **out-of-process EPC** so the shipped binary needs only the small `orc-rt` executor. Watch the new `orc-rt` project, since it replaces compiler-rt/orc.

5. **Deopt = "fall back to generic compiled code", built by us.** LLVM gives `deopt` bundles, widenable conditions and stackmaps, but no frame reconstruction. Compile the generic version with explicit resume blocks keyed by deopt IDs, and build a small runtime that materializes a generic frame from stackmap locations. Use widenable conditions (not `guard`) so GuardWidening/LoopPredication can hoist checks. Treat these passes as at-risk upstream, with few active maintainers.

6. **For phase 1, prefer guards that don't need deopt.** Specialized code that branches to an *in-function* generic slow path needs no stackmaps at all. That is also the only option under AOT. Reserve real deopt for the JIT tier, and for loop-hoisted checks where the code-size win is large.

7. **Inline caches:** use `llvm.experimental.patchpoint` (+ `anyregcc` for the miss handler) only in JIT-emitted code. In AOT code, use data-driven ICs (a shape-to-offset cache cell loaded per site), which are W^X-friendly and portable.

8. **Async/generators:** lower JS `async`/generators to LLVM coroutines.
   - Start with **switched-resume** (simplest, best tooling).
   - Have the frontend mark immediately-awaited calls `coro_elide_safe` so `CoroAnnotationElide` puts callee frames in the caller.
   - Evaluate the **async lowering + `swifttailcc` + `swiftasync`** combination later for lower-overhead await chains.
   - **Lua coroutines need stackful switching** and must not be planned on LLVM coroutines.

9. **Calling conventions:**
   - Use `preserve_most` for every runtime slow path.
   - Use `tailcc` + `musttail` where proper tail calls are required, which is Lua's language guarantee.
   - Use `preserve_none` only for x86-64/AArch64 internal dispatch, if ever.
   - Avoid relying on `musttail` with the C CC across prototypes.

10. **AOT feedback loop:** treat PGO / ICP / FunctionSpecialization / Propeller / BOLT as free wins for the runtime and stdlib. Build our *own* MLIR-level type/shape profile format, so that AOT PGO builds and the ORC JIT feed the same specializer.

11. **Front end:** evaluate **JSIR** (Google, MLIR, upstreaming RFC Apr 2026) as the JS source-level dialect before writing our own. It is AST-faithful and region-based, which suits lowering to a semantic "js-core" dialect. Study **ClangIR** and **Mojo** (now open source) for multi-level dialect pipeline structure, scopes/cleanups, and lifetime handling.

12. **Pin and track.** Statepoints, stackmaps, non-integral pointers, ORC ReOptimizeLayer and the byte type are all experimental or new, with no compat guarantee. Pin one LLVM release, and keep an LLVM-API abstraction layer at the MLIR→LLVM translation boundary. Budget one upgrade per release (Mar/Sep cadence).
