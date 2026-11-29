# 11 — LLVM / MLIR features, verified against source (2026-11-29)

Method: every claim below comes from source, commit history, PR metadata, or Discourse threads. Docs and web summaries were not used as evidence.

- **llvm/llvm-project.** Sparse blobless clone, read-only. Nothing was built or executed.
  - `main` @ `263f825f85d5` (2026-11-29). This is 24.0.0git.
  - `release/23.x` @ `f4215f9f611b` (2026-11-25). The version there is 23.1.7-pre, one patch past the apt 23.1.6 we use.
  - Merge-base of 23.x and main: `fb423ba07c3f` (**2026-07-14**). Anything committed to main after that date is **not in 23** unless it was cherry-picked. Ancestry below was checked with `git merge-base --is-ancestor <sha> origin/release/23.x`.
- **google/jsir** @ `5a714683c50a` (2026-11-24).
- **modular/modular** @ `c271fd99cb0c` (2026-11-29, depth 200).
- **PR metadata** comes from `gh pr view` / `gh api`. **Discourse** threads were read directly.
- **Docs format.** `llvm/docs/LangRef.rst` no longer exists: LangRef is `llvm/docs/LangRef.md` on both branches. Statepoints/ORCv2 are `.rst` on 23.x and `.md` on main (MyST migration, #223098/#223100, 2026-09-19). Line numbers below refer to whichever file exists on that branch.

Abbreviations: **23** = `release/23.x`, **main** = `origin/main`.

---

## 1. Byte type `bN`

### LLVM IR
- **Commit.** `80f2ef70f592`, PR **#178666** "[IR] Add initial support for the byte type" by pedroclobo, merged 2026-03-15. **In 23: yes.**
- **RFC.** https://discourse.llvm.org/t/rfc-add-a-new-byte-type-to-llvm-ir/89522, posted 2026-01-20 by N. Lopes for Lee/Lobo/Lopes/Mitenkov. Reviewers broadly supported it. boomanaiden154 asked for a flag-gated Clang rollout for 23, and the authors agreed. resistor raised CHERI and non-integral concerns, which were deferred. The RFC does not mention NaN-boxing or tagged values.
- **LangRef text.** 23 `llvm/docs/LangRef.md:4614`, main `:4768`. Verbatim:
  > The byte type represents raw memory data in SSA registers. It should be used when it cannot be determined whether a value holds a pointer or another type at run time, or if the value contains uninitialized or poison data. Frontends are expected to use a byte type when: 1. Lowering memory operations like memcpy and memmove … 2. Working with union types that can hold a pointer alongside a non-pointer type. 3. Working with possibly uninitialized data. … Each bit can be: An integer bit (0 or 1) / Part of a pointer value / poison. Any bit width from 1 bit to 2^23 … The per-bit semantics … are mid-end only. At the IR-to-MIR boundary both SelectionDAG and GlobalISel lower bN as the equi-sized integer scalar.
- **Bitcast semantics.** 23 `LangRef.md:13025-13052`. When a byte value is bitcast to `ptr`:
  - If any bit is poison, the result is poison.
  - *"If all bits of value are from the same pointer and are correctly ordered … the result is that pointer."*
  - *"Otherwise, the result is a pointer with the address given by the integer value of the input, and **without provenance**."*
  - Byte to int/float: *"provenance stripped without being exposed"*.
- **`bitextract` / `bitinsert`.** These are **main only**: `8ccb1826dad0`, PR #200605, 2026-09-25 (vector forms in #240182, 2026-11-13). Spec is at main `LangRef.md:12020` and `:12073`. `bitextract <ty>, <bty> src, i32 off` returns `src[off, off+bitwidth(ty))` "as if by a bitcast", and is poison if out of range. Optimizer support is still landing (GVN/EarlyCSE/InstSimplify folds, Nov 2026). Vectorizer, TTI and SelectionDAG pointer-memory-type PRs (#242517, #242516, #242624) are still **open**.
- **No arithmetic or comparison on `bN`.** The only operations are bitcast, load/store, freeze (per-bit), and on main bitextract/bitinsert.

### MLIR LLVM dialect
- **Commit.** `e559d43e47e1`, PR **#203795** "[mlir][LLVM] Add the `byte` type to the LLVM dialect" by zero9178, merged 2026-06-16. **In 23: yes.**
- **Type.** `!llvm.byte<N>`, defined at `mlir/include/mlir/Dialect/LLVMIR/LLVMTypes.td:68-88`.
- **Translation, both directions.** `mlir/lib/Target/LLVMIR/TypeToLLVM.cpp:71,99` and `TypeFromLLVM.cpp:39,101`.
- **Accepted as a compatible type.** It is listed in `LLVMTypes.cpp:897-911`, so `llvm.load`/`llvm.store` accept it (`isLoadableType`, `LLVMTypes.cpp:936`).
- **`llvm.bitcast` verifier.** It accepts any cast to or from byte with no further checks (`LLVMConversionOps.cpp:115-118`, which carries a `TODO` about size checking).
- **Not available on main or 23:**
  - No `llvm.bitextract` / `llvm.bitinsert` op (grep of `mlir/include/mlir/Dialect/LLVMIR` finds nothing).
  - No `llvm.mlir.constant` support for byte types: `ModuleTranslation.cpp` has no ByteType constant path.

### Can tsllvm use it today for NaN-boxed `i64` values?
**Not as the plan in 01 described.** A NaN-boxed pointer has tag bits in bits 48-63 that did not come from the pointer. Under the bitcast rule above, `bitcast b64 → ptr` then yields an address **without provenance**, so the result is no better than `inttoptr`. Unboxing needs masking, and `bN` has no `and`. `bitextract ptr, b64, 0` cannot help either: a 64-bit `ptr` cannot be extracted from 48 bits.

The byte type *does* work cleanly in two cases:

1. **Encodings where a heap pointer is stored as its raw bits.** The JSC-style "offset doubles" encoding does this: pointers have tag 0, and doubles are stored as `bits + 2^49`. Then `bitcast b64→ptr` on a value that came from a stored pointer returns *that pointer with provenance*. The tag test goes `bitcast b64→i64`, which drops provenance without exposing it. That is fine for a test.
2. **Memory traffic of unknown-kind values.** Examples are array element copies, `memcpy`-like spills, and generic property-slot moves. Here `b64` load/store is exactly the intended use.

**Cleanest path for tsllvm (23.1.6):**

- Keep `dyn.value` lowered to `i64` **in SSA for arithmetic and tag checks**.
- Use `!llvm.byte<64>` for **memory slots holding a `Value`** (object slots, array elements, closure cells).
- Choose a boxing scheme where object pointers are stored untagged. Then `llvm.bitcast !llvm.byte<64> → !llvm.ptr<1>` gives a provenance-carrying pointer at unbox sites that are dominated by a tag check.
- If we keep the NaN-box with pointer tag bits, unbox with `inttoptr` (exposes provenance) and accept the AA cost. Alternatively, keep the payload pointer in a separate SSA `ptr` produced at allocation and carried alongside.
- Wait for main's `bitextract` before relying on sub-field extraction. MLIR also needs an op for it, which does not exist yet.
- Byte-typed constants must be built as `llvm.bitcast (llvm.mlir.constant i64) → !llvm.byte<64>`.

---

## 2. Non-integral and unstable pointer address spaces

- **Landed.** `dde000a7d619`, PR #105735, which split the `ni` property into separate flags. RFC https://discourse.llvm.org/t/rfc-finer-grained-non-integral-pointer-properties/83176 (arichardson, 2024-11-15; final status post 2025-09-23). **In 23: yes.**
- **Syntax is identical on 23 and main.** 23 `LangRef.md:3505`, main `:3612`: `p[<flags>][<as>][(<name>)]:<size>:<abi>[:<pref>[:<idx>]]`.
  - `u` means unstable representation.
  - `e` means external state.
  - `z` / `o` give the null bit pattern, all-zeros or all-ones; the default is zeros.
  - Address space 0 cannot take `u` or `e`. The parser is at `llvm/lib/IR/DataLayout.cpp:448-481`, and `:481` rejects AS0.
- **Legacy `ni:` now means *unstable*.** 23 `LangRef.md:3596`, main `:3703`: *"marks pointer types with the specified address spaces as unstable … only supported for backwards compatibility, the flags of the `p` specifier should be used instead"*.
- **"Non-address bits"** are not a flag. They are implied by index width < pointer size.
- **Semantics of "unstable"** (23 `LangRef.md:716-745`):
  - The optimizer *"may not, in general, insert new dynamic occurrences of such casts"* (ptrtoint/inttoptr).
  - `llvm.ptrmask` is restricted.
  - Alignment facts must hold for every possible representation.
  - The section still opens with *"work in progress … experimental"* (`:669`).

**Implications for a non-moving, precise GC:**

1. **We need none of these flags.** RS4GC decides what a GC pointer is through `GCStrategy::isGCManagedPointer()`, not through the DataLayout (`RewriteStatepointsForGC.cpp:231-238`). The built-in `statepoint-example` and `coreclr` strategies hard-code `addrspace(1)` (`llvm/lib/IR/BuiltinGCs.cpp:84,113`), and the comment there says AS1 "has no special meaning". A plain, *integral* `addrspace(1)` is enough to mark heap references.
2. **Using `u` or `ni:` would cost optimizations** (no new int↔ptr casts, restricted ptrmask) and buy us nothing, because our objects never move.
3. **Ordering constraint.** If we later run RS4GC in "non-relocating" mode, the GC addrspace must survive until RS4GC runs. RS4GC runs late, before codegen. We must not `addrspacecast` it away early.
4. **Old caveat still present.** `llvm/docs/Statepoints.md:109-112` (main) still warns about a "known semantic hole in the definition of non-integral pointers … disable speculation of loads". This is another reason not to mark AS1 non-integral.

---

## 3. Statepoints / RS4GC, gc.root and shadow stack

- **RS4GC commit log** (`gh api commits?path=…RewriteStatepointsForGC.cpp`):
  - Every commit since mid-2025 is NFC or API churn: #186592, #177440 (2026-01, replace `getAllocatedType`), #224597, #230370, #232599, #234761.
  - Plus `f32da79dec` #235783 (2026-10-27), "Remove leftover typed pointer handling for gc.relocate".
  - **No functional work and no redesign.**
- **Related fixes on main:**
  - `7bb9626d5ab9` #208278, verifier buffer overflow on gc.statepoint (2026-07-10).
  - `276bcc700a4c` #206991, fixes the `gc.get.pointer.base` signature (2026-07-01).
  - `1087db094973` #238644, adds a RuntimeLibcalls signature for `__llvm_deoptimize`.
- **Open bugs, a selection** (`gh search issues statepoint --state open`). A burst of fuzzer-style reports came in Oct 2026, and none is fixed yet:
  - #237112: RS4GC copies `returned` onto statepoint args, verifier failure.
  - #235103: X86 "ran out of registers" with many deopt operands.
  - #237498: AArch64 BE segfault.
  - #235651: variadic statepoint omits SysV `%al`.
  - #234719: unnecessary spills of GC pointers.
  - #229404: RS4GC assertion on element-wise atomic memcpy.
  - #207508: indirect callee taken from an aggregate is mis-lowered.
  - #186229, #186220.
  - Long-standing: #61264 "Statepoint relocations fail on AArch64" (2023), #35450 (musttail turned into statepoint), #80638 (wasm crashes).
- **Doc status** (main `llvm/docs/Statepoints.md`):
  - Still "experimental … no forward or backward compatibility" (`:6-11`).
  - *"Today, only Aarch64 and X86_64 are supported."* (`:702`).
  - *"Relocations along exceptional paths are currently broken in ToT"* (`:747`).
  - "Simplifications for Non-Relocating GCs" (`:246-268`) shows `gc-live` listing **allocas** with no relocates. That is the mode a non-moving GC would use.
- **RFCs.** No deprecation or redesign RFC was found.
  - Searched Discourse for "statepoint" sorted by latest; the closest hits are 85352, 88852 and 90327.
  - nikic's RFC https://discourse.llvm.org/t/rfc-dont-use-llvm-experimental-intrinsics/85352 (2025-03-20) only stops *new* `llvm.experimental.*` names. It explicitly does not rename existing ones.
  - https://discourse.llvm.org/t/garbage-collector-examples-wanted/88852 (Nov 2025): the advice given was RS4GC on AS1 plus reading the stackmap section. The example cited is zero9178's JLLVM.
- **gc.root and shadow stack** (main `Statepoints.md:15-19`): *"mostly of historical interest … with one exception — its implementation of shadow stacks has been used successfully by a number of language frontends and is still supported."* `ShadowStackGC` is still registered (`BuiltinGCs.cpp`, `"shadow-stack"`). Nothing deprecates it.
- **MLIR exposure:**
  - No statepoint, stackmap, patchpoint or gcroot ops in `mlir/include/mlir/Dialect/LLVMIR/*.td` (grep is empty).
  - What does exist:
    - `llvm.func` `garbageCollector` (`LLVMOps.td:2181`, translated with `setGC` at `ModuleTranslation.cpp:2196`).
    - Generic operand bundles on `llvm.call`, `llvm.invoke` and `llvm.call_intrinsic` (`op_bundle_operands`/`op_bundle_tags`, `LLVMOps.td:789-791, 2788-2790`).
  - So `"gc-live"`/`"deopt"` bundles and `llvm.experimental.gc.statepoint` via `llvm.call_intrinsic` can be spelled. The easier path is to emit `gc "statepoint-example"` (or our own strategy) and let RS4GC insert statepoints.
  - Main also preserves bundles on import now (`4d8093c0120c` #244258).

Verdict: RS4GC is maintained only for compile fixes. Fuzzers are finding many crashes and nobody is fixing them. Use it only for root-set stackmaps in non-relocating mode, x86-64 and AArch64 only, and keep a shadow-stack fallback.

---

## 4. ORC ReOptimizeLayer and the orc-rt project

**Code** (main `llvm/include/llvm/ExecutionEngine/Orc/ReOptimizeLayer.h`, 188 lines; `llvm/lib/ExecutionEngine/Orc/ReOptimizeLayer.cpp`, 358 lines).

**History:**
- `188ede28e0` "Implement basic reoptimization" (2024-10-11, a reland of #67050).
- `01effcd82d` **#173204** (2025-12-23): calls go through `__orc_rt_reoptimize`; adds `addOrcRTLiteSupport`. **In 23.**
- 2026 work (#212434, #228628, #241133, #241702) moves it onto the new "call-controller handler" / `sps::HandlerSpec` plumbing. That work is main only, after the branch.

**How it works, from the code:**

- `emit()` (`.cpp:149-191`):
  - A materialization unit with any non-callable symbol is passed straight to the base layer. So globals are never reoptimized.
  - Otherwise it saves a clone of the **un-instrumented** module (`createMaterializationUnitState`, then `cloneToNewContext`).
  - It then runs `AddProfilerFunc` **on the first version only**.
  - It renames every definition to `<name>.__def__.<version>` (`emitMUImplSymbols`, `.cpp:222-261`), defines that in a fresh `ResourceTracker`, and finally emits **redirectable symbols** under the original names (`RSManager.emitRedirectableSymbols`).
- Default profiler `reoptimizeIfCallFrequent` (`.cpp:193-219`):
  - Uses one **non-atomic** internal `i64` counter per *module*, not per function.
  - Each function entry does load, add and store, and when the counter `== CallCountThreshold` (=10, `.h:82`) it calls `__orc_rt_reoptimize(MUID, CurVersion)`.
- `rt_reoptimize` (`.cpp:263-300`):
  - Exits early if a newer version exists or a reoptimization is already in flight (`tryStartReoptimize`).
  - Clones the saved original IR and calls the user `ReOptimizeFunc(Parent, MUID, CurVersion+1, OldRT, TSM)`.
  - Emits version N+1, then calls `RSManager.redirect(JD, …)`.
  - The header says `OldRT` must be kept alive *"until it can be guaranteed that every invocation of the old function definitions has been terminated"* (`.h:39-47`). Frames already running stay on old code: there is **no OSR**, only call-boundary switching.
- Runtime glue:
  - `registerRuntimeFunctions` wires the dispatch handler.
  - `addOrcRTLiteSupport` (`.cpp:66-140`) injects IR for `__orc_rt_reoptimize` and `__orc_rt_reoptimize_tag` that calls back into `orc_rt_lite_reoptimize_helper`. It is **in-process only**, and must not be combined with a loaded ORC runtime.
  - The full-runtime counterpart is `compiler-rt/lib/orc/reoptimize.cpp`. The new top-level `orc-rt` has **no** reoptimize support (grep is empty).
- Test (`llvm/unittests/ExecutionEngine/Orc/ReOptimizeLayerTest.cpp:140-191`):
  - One test, `BasicReOptimization`. It uses `JITLinkRedirectableSymbolManager` plus `addOrcRTLiteSupport`.
  - The ReOptimizeFunc rewrites `ret 42` to `ret 53`. The test checks that calls `0..10` return 42 and the next returns 53.
  - It is **skipped** on COFF, SystemZ, i386, PPC, RISC-V, ARM/arm64e (`:44-101`). Effectively it is tested only on x86-64 and AArch64 ELF/MachO.

**Implications for tsllvm:**
- ReOptimizeLayer only manages functions **it** JIT-emitted from LLVM IR. AOT-compiled functions are not redirectable. To tier up an AOT function, our AOT code must call through our own indirection cell or stub, which ORC (or our runtime) patches.
- ReOptimizeLayer works at the LLVM-IR level. Our specializer runs on MLIR, so `ReOptimizeFunc` would either re-lower from MLIR bytecode we keep per MU, or ignore the passed `TSM` and substitute our own module. The latter is legal because the callback mutates `TSM` in place.
- Use it as a reference implementation and write our own small layer. The upstream one has these limits: profiler on the first version only; non-atomic per-module counter; hard-coded threshold; one test.

**orc-rt** (top-level `orc-rt/`):
- First commit `ee7a6a45bdba` #113499, 2025-08-19. **465 commits on main; 245 already on 23.**
- Very active: 15+ commits in the week of 2026-11-16 to 25, including dlfcn-host, NativeDylibManager, SimpleNativeMemoryMaps and AllocAction APIs.
- `orc-rt/docs/index.md:15-19`: *"The ORC Runtime is a new, experimental project … neither the ABI nor API are stable … use an ORC Runtime from the same build as their LLVM ORC libraries."*
- RFC https://discourse.llvm.org/t/rfc-move-orc-executor-support-into-top-level-project/81049 (lhames, 2024-09-04). Support came from Julia (vchuravy) and LLDB (JDevlieghere). No formal decision was posted, and it landed as an LLVM *runtime*.
- `compiler-rt/lib/orc` still exists on main and has not been replaced yet.
- Not verified: whether apt.llvm.org packages ship orc-rt.

---

## 5. Coroutines

- **Switched-resume ABI change in 23.** `1a5822e3c942`, PR #198943 "[coro] Use C calling convention for C++20 coroutines" (2026-05-28), **in 23**. `getResumeFunctionCC()` returns `CallingConv::C` for `coro::ABI::Switch`: *"so that resume/destroy function pointers stored in the coroutine frame are interoperable with other compilers"* (23 `llvm/include/llvm/Transforms/Coroutines/CoroShape.h:212-218`).
- **`coro_elide_safe`.** This is an *enum* function attribute (`llvm/include/llvm/IR/Attributes.td:430`).
  - `CoroSplit` creates the `.noalloc` ramp only for **Switch ABI** coroutines. It does so only when some caller is a presplit coroutine whose call site has the enum attribute, and the callee is not `noinline` (`CoroSplit.cpp:2059-2069, 2095-2097, 2125`).
  - `CoroAnnotationElidePass` (`CoroAnnotationElide.cpp:112-210`) rewrites such calls to `.noalloc` with a caller-frame alloca. It skips them when the block frequency is below `CoroElideBranchRatio` times entry frequency (`:150-170`).
  - Both passes are in the **default pipeline** (23 `llvm/lib/Passes/PassBuilderPipelines.cpp:1059-1060, 1111-1113`).
- **Main-only changes since the branch:**
  - `fbc5841e95f2` #211163, "[CoroElide] Remove restriction that the ramp function be inlined" (2026-07-22). **Not in 23.**
  - `a81d8421d43a` #219870, more precise coro.alloc/begin memory effects.
  - `5700f6fefdc5` #221374, suspend index is no longer sub-word.
  - #240036/#240037, frame-alloca and promise-alias fixes.
  - CoroEarly/CoroCleanup analysis-invalidation trims.
- **MLIR LLVM dialect coroutine ops:**
  - **23 has** `llvm.intr.coro.{id,begin,size,align,save,suspend,end,free,resume,promise}`.
  - **Main adds** `coro.{alloc,destroy,done,frame,noop,is_in_ramp,dead,await.suspend.void/bool/handle}`: `0a9cfa09242a` #214099 (2026-08-06, for CIR), **not in 23**.
  - Neither branch has retcon or async ABI ops (`coro.id.retcon*`, `coro.id.async`, `coro.suspend.async`). They can only be emitted via `llvm.call_intrinsic`.
  - `presplitcoroutine` on a function goes through `passthrough`, which maps names with `llvm::Attribute::getAttrKindFromName`, so it becomes the enum attribute (`ModuleTranslation.cpp:1138`).
- **`coro_elide_safe` cannot be spelled correctly from MLIR on either branch:**
  - `llvm.call` has no `passthrough`.
  - Its `default_func_attrs` dictionary becomes **string** attributes via `llvm::Attribute::get(ctx, name)` (`ModuleTranslation.cpp:2090-2099`).
  - `CB->hasFnAttr(Attribute::CoroElideSafe)` checks the enum, so a string attribute is silently ignored.
- **Suitability for JS async functions and generators:**
  - Switch ABI with heap frames works today from MLIR on 23. You can use `llvm.intr.coro.*`, or `llvm.call_intrinsic` for `coro.destroy`/`coro.done` on 23.
  - Generators map cleanly to Switch ABI.
  - Elision requires adding the enum attribute through a translation-interface hook (see §11).
  - Prior art: **Mojo does not use LLVM coroutines**. It splits coroutines itself in MLIR: `Mojo/lib/Transforms/LowerAsyncFunctions.cpp` ("Hot/Cold ramp", coroutine type = header + frame) and `SuspendCrossings.cpp`. That is a workable alternative if CoroSplit's limits hurt us: it would give us MLIR-level frame layout, escape-driven frame elision, and no presplit restrictions.

---

## 6. `preserve_none` / `preserve_most` in MLIR

- **`preserve_mostcc` and `preserve_allcc`.** These have long existed in `CConv` (23 `LLVMEnums.td:189-192`).
- **`preserve_nonecc`.** Added by `3c75bdbc8211` **#242182** "[MLIR][LLVM] Add PreserveNone calling convention" (2026-11-13). This is **main only, not in 23** (main `LLVMEnums.td:187`).
  - On 23.1.6 MLIR cannot express it.
  - Workaround: translate, then set `F.setCallingConv(CallingConv::PreserveNone)` in a post-translation fixup. Or use `amendOperation` on a discardable attribute.
- **`tailcc` and `swifttailcc`.** Both are present (`LLVMEnums.td:181,185`).
- **Swift parameter attributes.** `swiftself`, `swiftasync` and `swifterror` are **not** in MLIR's name→kind map (`mlir/lib/Target/LLVMIR/AttrKindDetail.h:22-78`). They need a dialect `convertParameterAttr` hook.
- **`captures`.** Only `captures(none)` is spelled, as `llvm.nocapture`. Import has a TODO for the finer forms (`ModuleImport.cpp:3350-3357`), so `captures(address)` is not expressible.

---

## 7. MLIR ownership-based buffer deallocation, and mem2reg/SROA for `dyn.local`

**Ownership-Based Buffer Deallocation** (`mlir/lib/Dialect/Bufferization/Transforms/OwnershipBasedBufferDeallocation.cpp`, 1065 lines):
- **memref-only.** `isMemref(v) = isa<BaseMemRefType>` (`:49`), and every rule keys on memref operands and results.
- **Ownership lattice.** `Ownership` {Uninitialized, Unique(indicator `i1`), Unknown}, with `combine()` (`BufferDeallocationOpInterface.h:46-79`). Ownership is tracked per block, and runtime `i1` ownership indicators are threaded across branches and function boundaries.
- **Extension point for custom ops.** `BufferDeallocationOpInterface::process` and `materializeUniqueOwnershipForMemref` (`.td:24-60`).
- **Header TODO (`:14-17`):** *"The current implementation does not support explicit-control-flow loops and the resulting code will be invalid with respect to program semantics. However, structured control-flow loops are fully supported."*
- Recent commits are maintenance only (#245059, #218916, #203552).
- **Verdict.** Not reusable for JS values: wrong type, no aliasing heap, and CFG loops would miscompile. The algorithm can be copied: per-value `i1` ownership lattice, plus `dealloc` with retained lists, plus the `buffer-deallocation-simplification` pattern set. Our `dyn` dialect is CFG-based, so the loop limitation matters.

**Mem2Reg / SROA** (`mlir/include/mlir/Interfaces/MemorySlotInterfaces.td`, `mlir/lib/Transforms/Mem2Reg.cpp`, `SROA.cpp`):
- **Dialect-agnostic.** Implement these interfaces:
  - `PromotableAllocationOpInterface` (`getPromotableSlots`, `getDefaultValue`, `handleBlockArgument`, `handlePromotionComplete`) on the alloca-like op.
  - `PromotableMemOpInterface` (`loadsFrom`, `storesTo`, `getStored`, `canUsesBeRemoved`, `removeBlockingUses`) on loads and stores.
  - Optionally `PromotableOpInterface` for ops that merely use the pointer, such as lifetime markers and debug ops.
- **Entry points.** The public API is `mlir::tryToPromoteMemorySlots(...)` (`Mem2Reg.cpp:1061`), and the passes are `--mem2reg` (`:1122`) and `--sroa` (`SROA.cpp:258`). A `MemorySlot` is `{Value ptr, Type elemType}`, so the pointer can be our own `!dyn.ref` type.
- **2026 additions, all in 23:**
  - `239ca11a55` #185036 (2026-03-23), **region control flow and SCF support** (`PromotableRegionOpInterface`).
  - `5dc8711b4e` #196924 (2026-05-28), `PromotableAliaserInterface` for **promotion through view/aliasing ops**.
  - `8da9d925ac` #198552 (2026-06-10), a bug fix.
  - Main only: `36c964e420` #233705 (2026-11-10, wrapped blocking uses) and `22e8050bc4` #230330.
- **SROA.** `DestructurableAllocationOpInterface`, `DestructurableAccessorOpInterface` and `DestructurableTypeInterface` would let a `dyn.local` of a fixed-shape record be split per field.
- **Verdict: usable now.** This is the right replacement for any hand-rolled local promotion. Mojo uses its own Mem2Reg/SROA (`Mojo/lib/Transforms/Mem2Reg.cpp:582`) because its HLCF CFG analysis differs. We do not have that constraint.

---

## 8. JSIR (google/jsir)

- **License and activity.**
  - Apache-2.0 (`LICENSE`).
  - First commit 2024-10-11, 117 commits. Latest is 2026-11-24, and there are 76 commits in the last 6 months.
  - Mostly authored by "Google JSIR Bot" with "No public description" messages, i.e. a copybara mirror of an internal repo.
  - Bazel-only build.
  - LLVM is pinned to the Google-monorepo commit `030e74c2808a` (`bazel/extensions.bzl:8`).
  - Depends on QuickJS 2024-01-13 and **Babel**, which runs inside QuickJS: `maldoca/js/babel`, `maldoca/js/quickjs_babel`.
  - `JSIR_ALLOWED_USERS = ["//:__subpackages__"]` (`maldoca/js/allowed_users.bzl`), so Bazel visibility is restricted to the repo.
- **Dialect** (`maldoca/js/ir/*.td`):
  - Two dialects, `jsir` and `jshir` (`jsir_dialect.td`).
  - The dialect object embeds a QuickJS runtime and context for constant folding (`jsir_dialect.td`, `extraClassDeclaration`).
  - **Exactly one type**, `!jsir.any` (`jsir_types.td`).
  - 90 ops are **generated from an AST spec** (`jsir_ops.generated.td`, 1336 lines, from `maldoca/astgen`), and they map almost one-to-one to ESTree/Babel nodes. Control-flow statements are `jshir` ops with regions, e.g. `jshir.if_statement` with `StmtRegion $consequent` and optional `$alternate` (`:381-394`).
  - Variables are **string names**: `jsir.identifier` has `StrAttr $name` (`:162-189`). There is no SSA binding and no scope resolution in the IR; scopes are computed in `analyses/scope.cc`.
  - **No TypeScript nodes** (0 `TS*` ops).
- **Transforms.** Only source-level transforms ship: constant propagation, DCE, split declarations and sequences, normalize object properties. No lowering toward a semantic or CFG dialect exists.
- **RFC** https://discourse.llvm.org/t/rfc-jsir-a-high-level-ir-for-javascript/90456 (2026-04-08). The authors would "be very happy to upstream JSIR into MLIR, similar to WasmSSA". They raised the QuickJS and Babel/SWC dependencies themselves as open questions. There were **3 replies, none from MLIR maintainers**, and one objection (conartist6) about comment storage being non-incremental. **No decision; effectively stalled.**
- **Fit as our front dialect: no.**
  - It requires a Babel AST, but we use oxc.
  - It carries a QuickJS dependency inside the dialect.
  - It has no TypeScript, a single `any` type, and name-based variables.
  - It is aimed at a lossless round-trip to source, which we do not need.
  - It has a Bazel/monorepo LLVM pin, against our LLVM 23.
- **Worth borrowing:**
  - The region-structured statement ops (`jshir.*`), as a model if we ever want a structured pre-CFG level.
  - Their region-aware dataflow helpers (`analyses/conditional_forward_dataflow_analysis.h`).
  - The idea of generating ops from an AST spec (`astgen`).

---

## 9. Mojo "compiler open-sourced": what the repo actually contains

`modular/modular` @ `c271fd99cb0c`.

- **README** (`README.md:44-55`): *"Mojo compiler: /Mojo (since August 2026)"*, alongside the stdlib (since Mar 2024), GraphCompiler, MLRT and others.
- **License.** Apache-2.0 with LLVM Exceptions (`LICENSE`). File headers read "Copyright (c) 2026, Modular Inc."
- **Real compiler source is present.** `Mojo/lib` has 299 `.cpp` files, about 218 kLoC:
  - `MojoParser`: 69 k
  - `Compiler`: 34 k
  - `KGENDialect`: 21 k
  - `Transforms`: 18.5 k
  - `KGENToLLVM`: 12 k
  - `LowerLIT`: 10 k
  - `Elaborator`: 9 k
  - `LITDialect`: 8.6 k
  - `POPDialect`: 7.3 k
  - `HLCFDialect`, `CODialect`, `DepGraphDialect`, `Interpreter`, `MojoLLDB`, REPL and Jupyter
- **TableGen** for the dialects is under `Mojo/include/Mojo/*Dialect/`.
- **ASAP destruction, i.e. lifetime and destructor insertion,** is `Mojo/lib/LowerLIT/CheckLifetimes.cpp`, 6260 lines. Its header says it "checks value lifetime invariants … also inserts destructors for implicitly destroyed values".
- **Development is public.** Commits land daily, e.g. 2026-11-29 "[mojo-lang][Accesses] Refine call lifetime effects".
- **Notable for us:**
  - Its own MLIR Mem2Reg and SROA.
  - Its own coroutine splitting (`LowerAsyncFunctions.cpp`, `SuspendCrossings.cpp`, `FrameAnalysis.cpp`).
  - Bitcode writers for LLVM 17/19/21 (`Mojo/lib/Compiler/ObjectCompiler/LLVM/Bitcode/{17,19,21}`), so it can emit older bitcode for external toolchains.
  - It builds with Bazel and LLVM pulled in via `bazel/public-patches/llvm.MODULE.bazel`.
- **Not verified:** the exact open-sourcing date (Aug 18). With a depth-200 clone the first commit adding `Mojo/lib` was not reachable. Whether any piece remains binary-only was not exhaustively checked, though `Mojo/docs/compiler/testing.md` refers to "prebuilt packages" only for test inputs.

---

## 10. Main-branch changes relevant to dynamic languages (2026-05-29 → 2026-11-29)

From `git log origin/main --since=2026-05-29` over IR, Orc, Coroutines, MLIR LLVMIR, Target/LLVMIR and orc-rt: 1591 commits, filtered by hand. In-23 status is marked.

| SHA / PR | Date | What | In 23 |
|---|---|---|---|
| `e559d43e47e1` #203795 | 06-16 | MLIR `!llvm.byte<N>` | yes |
| `c07bc2962c5f` #203304 | 06-25 | `noipa` function attribute | yes |
| `67aaa03dac58` #195640 | 06-02 | builtin MLIR `TokenType` | yes |
| `80ad2966e290` #201642 | 06-06 | musttail: optional bitcast before ret removed | yes |
| `fbc5841e95f2` #211163 | 07-22 | CoroElide no longer requires an inlined ramp | **no** |
| `0a9cfa09242a` #214099 | 08-06 | MLIR coro ops (alloc/destroy/done/await.suspend…) | **no** |
| `376794abcc9b` #206445 | 08-20 | `nofreeobj` param/ret attribute (in MLIR via #222137) | **no** |
| `8ccb1826dad0` #200605 | 09-25 | `bitextract`/`bitinsert` instructions and lowering | **no** |
| `e56c2cefc3e7` #225399 | 09-23 | `llvm.strip.invariant.group` removed | **no** |
| `934ae514da7f` #229107 / `29075cb86418` #229105 | 10-16 | bitcast-through-byte folding rules | **no** |
| `fca2e8ac6f8c` #235687 | 10-26 | guard/deoptimize memory effects moved to declaration | **no** |
| `847ab2542085` #240885 | 11-11 | IRBuilder GEP canonicalization (ptradd-style) **on by default** | **no** |
| `3c75bdbc8211` #242182 | 11-13 | MLIR `preserve_nonecc` | **no** |
| `4d8093c0120c` #244258 | 11-24 | MLIR import preserves operand bundles | **no** |
| `c09d9bfbbf3b` #243407 | 11-26 | verifier: `captures(ret: …)` requires a pointer return | **no** |
| `3323d432ed79` #235879 | 11-27 | ORC SystemZ lazy call-through and stubs | **no** |
| `6428706c82` #246250 | 11-27 | MLIR `strictfp` on `llvm.func` and calls | **no** |
| orc-rt (many) | Jul–Nov | TaskGroup tokens, dlfcn-host, NativeDylibManager, SimpleNativeMemoryMaps | partly |

No GC, statepoint or stackmap feature work landed. The pointer-semantics effort (byte type, bitextract, ptradd GEP canonicalization, `nofreeobj`, `captures`) is where activity is.

---

## Corrections to 01-llvm-mlir-features.md

1. **§1.5 and §9.1, byte type for NaN-boxed values: overstated.** 01 calls it "the first upstream-blessed way to represent a NaN-boxed … Value … without provenance laundering" and says to "unbox with bitcast/bitextract to ptr".
   - The LangRef bitcast rule gives **no provenance** when the tag bits are not the pointer's own bits.
   - `bN` has no masking operation.
   - `bitextract` is main-only and **not exposed in MLIR**.
   - The byte type only helps for memory slots and for encodings that store pointers raw (see §1).
2. **§1.4: "the old all-or-nothing `ni:`" is now "unstable".** `ni:` is kept only for backward compatibility and means `u`. "Non-address bits" is not a flag but follows from index width < pointer size.
3. **§9.2: "use a marker non-integral addrspace".** RS4GC does not need non-integrality. It uses `GCStrategy::isGCManagedPointer` (`RewriteStatepointsForGC.cpp:231-238`, `BuiltinGCs.cpp:84,113`). Marking AS1 `ni`/`u` only costs optimizations. Use an integral AS1.
4. **§1.1: "Known holes" and "maintenance mode" are confirmed but understated.** There are about 10 open crash and miscompile bugs filed in Oct 2026, and none is fixed (§3). There is also a long-standing AArch64 relocation bug, #61264.
5. **§4: "Classic CoroElide depends on the ramp being inlined".** This is fixed on main (`fbc5841e95f2`) but still true on 23.
6. **§4 and §9.8:** `coro_elide_safe` cannot be emitted from MLIR, because `default_func_attrs` become string attributes. A translation hook is needed.
7. **§7: "MLIR's LLVM dialect exposes … coroutine intrinsics".** On 23 this is only a subset: no destroy/done/alloc/noop/await.suspend, and no retcon or async ops on either branch.
8. **§3 and §9.9: CC table.** `preserve_nonecc` is **not available from MLIR in 23**, only on main (#242182). `swiftasync`, `swiftself` and `swifterror` param attributes are not available from MLIR on either branch.
9. **§7: ownership-based dealloc "across CFG".** The code says explicit-CFG loops produce **invalid code** (`OwnershipBasedBufferDeallocation.cpp:14-17`). It is memref-only.
10. **§5: ReOptimizeLayer "exactly the primitive tsllvm wants".** Too strong.
    - It only redirects functions ORC itself JIT-emitted.
    - Its profiler runs on the first version only, with a non-atomic per-module counter and a hard-coded threshold of 10.
    - It has one unit test, skipped on most non-x86-64/AArch64 targets.
    - The full-runtime path lives in `compiler-rt/lib/orc/reoptimize.cpp`; the new `orc-rt` has no reoptimize support.
11. **§5: orc-rt "landed 2025-08-18, will replace compiler-rt".** The commit date is 2025-08-19 (`ee7a6a45bdba`). Its own docs say "new, experimental … neither the ABI nor API are stable". `compiler-rt/lib/orc` has not been replaced yet.
12. **§7 and §9.11: JSIR "directly relevant as a front-end dialect".** It is not a fit (§8). The RFC got no maintainer response.
13. **§7, Mojo.** The open-sourcing claim is confirmed by repo contents (§9). Add that Mojo does its own coroutine lowering and its own Mem2Reg/SROA rather than using LLVM's.
14. **§0 timeline.** Add MLIR byte type (#203795) in 23 and `noipa` in 23. Main additions: `nofreeobj`, ptradd-style GEP canonicalization on by default (`847ab2542085`, Nov 11), and MLIR `preserve_none`.
15. **Doc file names.** The docs are `.md` now: LangRef.md is on both branches, and Statepoints, Coroutines and ORCv2 are `.md` on main. 01's `.md.txt` `_sources` links point at the rendered site, not the source.

---

## Concrete changes tsllvm should make now

1. **Memory representation of `Value`:**
   - Lower `dyn` value *slots* (object fields, array elements, closure cells, spill buffers) to `!llvm.byte<64>` loads and stores.
   - Keep SSA arithmetic and tag tests on `i64` via `llvm.bitcast`.
   - Build byte constants as `bitcast(i64 const)`.
   - Decide the boxing scheme so that **object pointers are stored as raw pointer bits** (JSC-style double offset). Then `llvm.bitcast !llvm.byte<64> → !llvm.ptr<1>` after a tag check keeps provenance.
   - If we keep pointer tag bits, use `inttoptr` explicitly and document the AA cost.
2. **GC pointer address space:**
   - Use **integral `addrspace(1)`** for heap pointers, and do not add `u`/`ni:` to the DataLayout. MLIR passes `llvm.data_layout` through verbatim (`ModuleTranslation.cpp:2682-2683`).
   - Write our own `GCStrategy` (`UseStatepoints=UseRS4GC=true`, `isGCManagedPointer: AS==1`), registered via `GCRegistry::Add`.
   - Use RS4GC only in non-relocating fashion: ignore `gc.relocate` results, or switch to the explicit form with allocas.
   - Ship `shadow-stack` as the portable fallback.
   - Add regression tests around the open RS4GC bugs: `returned` args, variadic callees, many deopt operands.
3. **Locals:** implement `PromotableAllocationOpInterface` on `dyn.local` and `PromotableMemOpInterface` on `dyn.load`/`dyn.store`. Run upstream `--mem2reg` (and `--sroa` with the `Destructurable*` interfaces for fixed-shape records). If we keep structured ops, add `PromotableRegionOpInterface` and use `mlir::tryToPromoteMemorySlots` directly. Delete any hand-written promotion.
4. **Translation extension point.** Register an `LLVMTranslationDialectInterface` for `dyn` (or a small `tsllvm.llvm` attribute dialect) whose `amendOperation` / `convertParameterAttr` hooks emit what MLIR cannot spell on 23.1.6:
   - the **enum** `coro_elide_safe` on calls;
   - `preserve_nonecc`;
   - `swiftasync`/`swiftself`;
   - `captures(address)`;
   - `nofreeobj`, when we move to 24.
5. **Coroutines (async functions and generators):**
   - Use Switch ABI.
   - Mark functions `passthrough = ["presplitcoroutine"]`.
   - Emit `llvm.intr.coro.*` on 23, and `llvm.call_intrinsic "llvm.coro.destroy"` / `"llvm.coro.done"` until we move to 24.
   - Tag immediately-awaited calls with enum `coro_elide_safe` through the hook in item 4.
   - Keep Mojo's MLIR-level coroutine splitting (`LowerAsyncFunctions.cpp`) as plan B.
6. **Calling conventions:** use `CConv::PreserveMost` on runtime slow paths now, since it is available in 23. Defer `preserve_none` until 24 or the amend hook.
7. **Ownership/RC:** do not use `ownership-based-buffer-deallocation`. Port only its `Ownership` lattice idea (Unique with an `i1` indicator, Unknown) into our RC pass, and handle CFG loops ourselves. Read Mojo's `CheckLifetimes.cpp` for last-use destructor insertion.
8. **JIT tier, later:**
   - Have AOT code call hot generic functions through a patchable indirection cell.
   - Prototype on ORC `RedirectableSymbolManager` (`JITLinkRedirectableSymbolManager`), with our own profiler and atomic per-function counters rather than `reoptimizeIfCallFrequent`.
   - Use `addOrcRTLiteSupport` only for in-process experiments.
   - Pin to one LLVM version, because the ORC handler plumbing changed again on main (#228628, #241133).
9. **Front end:** do not adopt JSIR. Keep oxc → `dyn`. Optionally mirror `jshir`'s region-structured statements if we add a structured pre-CFG level.
10. **Version pinning:** stay on 23.1.x for now. Track the 24 list in §10: `bitextract` in MLIR (not yet upstream), MLIR coro ops, `preserve_none`, `nofreeobj`, CoroElide without inlining, and default GEP canonicalization. Do not rely on typed GEPs.
