# Bespoke specialization inventory

Inventory for [#1054](https://github.com/Rajaniraiyn/tsllvm/issues/1054), taken at main `036b471c6` (2026-12-04). It lists every hand-written fast path, compile-time fold and special case that sits next to a general path, with its size, the fact it relies on, and what would let the general mechanism ([specializer](../docs/design/specializer.md)) produce the same code. The census of what LLVM does to runtime calls today is in [measurements](measurements.md#specialization-census).

Line counts cover the bespoke logic only, not whole files, unless the whole file is the special case. Ranges were read at the commit above.

Each row has one class:

- **S**: a specialization next to a general path. It is deleted only when the general mechanism reproduces its code and the measurement holds. Until then it stays, with the measurement that justifies it and the blocker that stops the general mechanism.
- **R**: a reachability or link-demand decision (closed-world pruning). Its general replacement is a build-time realm snapshot plus property-level dead-code elimination, not LLVM specialization.
- **O**: the only implementation, staged at build time: AOT `eval`, the `Function` constructor, RegExp literals. These are not fast paths. Build-time execution would subsume them only once the compiler can run its own front end on constant source, so they stay.
- **L**: a heap layout or representation choice that LLVM cannot make (native-typed cells, captures by value). These stay as producers of facts.

"GM" in the last column stands for the general mechanism: transparent inlinable runtime, facts as IR, build-time execution of pure calls, and guarded residualization.

## Summary

| Area | Rows | Lines | S | R | O | L | other |
|---|---:|---:|---:|---:|---:|---:|---:|
| Front end, code-shape specializations | 38 | 8,421 | 4,785 | 79 | 3,540 | – | 18 + 40 |
| Front end, fact producers (closed-world analyses, hints) | 7 | 2,143 | – | – | – | – | – |
| Backend (MLIR conversion, dyn folders, LLVM pipeline) | 47 | 5,481 | 3,586 | 1,571 | – | 312 | 12 |
| Runtime (bespoke entry points and duplicates) | 28 | 1,452 | 1,177 | – | – | 275 | – |
| **Total** | **120** | **17,497** | **9,548** | **1,650** | **3,540** | **587** | **70** |

"Other" counts diagnostics and target policy. The backend S column includes the 227 lines of ScalarBindings unboxing, which is only partly reachable by LLVM (S/L). **S** is the set to classify, 9,548 lines in 90 rows: each row is either deleted because the general mechanism reproduces it, or kept with its measurement and blocker.

The five largest S rows:

1. Intl option compilers and immediate-call lowerings: 2,225 front-end lines plus 831 backend lines. These are hand ports of the runtime's option resolution into Rust.
2. Dynamic forwarders, `call`/`apply`/`Reflect.apply`: 550 lines.
3. Guarded int32 loop versions (`Int32Loops.inc`): 274 lines.
4. ScalarBindings unboxing: 227 lines, partly S.
5. Generator fusion: 218 lines.

## Front end (`crates/tsllvm-frontend/src`)

| Location | Lines | Class | Specializes | Fact | What lets GM produce it |
|---|---:|---|---|---|---|
| codegen/json.rs:10-34, 43-67; intrinsics.rs:163-168 | 56 | S | `JSON.parse("<primitive>")` becomes a constant | Constant argument; pristine JSON (closed world) | Build-time execution of `tsllvm_rt_builtin_json_parse` under the identity guard |
| codegen/json.rs:36-40, 68-133 | 71 | S | `JSON.stringify({…})` of a fresh literal becomes `json_stringify_record` | Fresh non-escaping literal, static keys | Inlined stringify over a known shape, plus allocation removal (allocator attributes) |
| codegen/json.rs:135-192; expressions.rs:39-41 | 61 | S | `JSON.parse("{…}").k` becomes a constant | Constant text and key | Build-time execution, then a load from an immutable build-time object (constant objects in IR) |
| codegen/generator_fusion.rs:1-212; iterators.rs:141-146 | 218 | S | `for…of` over a local counting `function*` becomes a native loop (`generator_fold_guard`) | Callee identity, non-escaping generator | Inline the resume state machine into the consumer, then SROA the iterator record and the frame. Needs an inlinable `resume` (today it is an indirect `frame->resume`) |
| codegen/binary_loops.rs:1-201; statements.rs:303 | 202 | S | `a[i]` loops with a literal bound become `f64_span` plus native loads | Float64 backing (guard), local receiver | Inlined typed-array get/set, plus loop versioning or LICM of the kind/length guard (F.12) |
| codegen/hinted_entries.rs:1-156; functions.rs:182 | 157 | S | Numeric-hinted arithmetic leaf gets a private f64 clone | TS hints, pure arithmetic body | Guarded clone by representation (function specialization on a tag fact) |
| codegen/type_hints.rs:31-85; expressions.rs:72-76 | 60 | S | Hinted `a - b` becomes `number_pair` plus `number_sub` | TS hints | Inlined `binary_sub` fast path with the hint as an assumed tag under a guard, for every operator |
| codegen/switch.rs:4-71, 93 | 69 | S | int32-case `switch` becomes `cf.switch` | Literal int32 cases, number guard | Inlined `===` gives `fcmp` chains that LLVM turns into switches (SimplifyCFG) |
| codegen/direct_calls.rs:1-112; closures.rs:939-946; expressions.rs:198-200 | 123 | S | Unmutated function declarations and IIFEs become direct `func.call` | Callee identity | Constant closure value plus devirtualization of `fn->code` |
| codegen/stack_sites.rs:184-233 | 50 | S | Trivial strict callees skip the stack-site scope | Syntactic no-throw | `nounwind`-style no-throw inference on the callee |
| codegen/static_conditions.rs:1-61; expressions.rs:89-97; statements.rs:132-148, 173-176, 327-336 | 101 | S | Literal and `typeof NodeGlobal` conditions pick the arm statically | Constant condition, realm table | Constant folding plus DCE. It also hides unsupported constructs in dead arms, which needs lazy lowering to keep |
| analysis.rs:71-92; expressions.rs:79-84 | 28 | S | `true && x` and similar | Literal left side | Constant folding of `truthy` |
| codegen/operators.rs:303-356; intl/prototypes.rs:6-17; analysis/realm.rs:31-66 | 102 | S | `typeof` folds for known bindings and host globals | Binding resolution, realm table | Fold `typeof` over a known kind; host table becomes realm-snapshot data |
| codegen/objects.rs:296-372 | 75 | S | `delete id` becomes a constant | Reference kind | Required by the spec; little to gain |
| codegen/bindings.rs:191-202 | 12 | S | `undefined`/`NaN`/`Infinity`/`Array` constants | Unshadowed global | Realm-constant facts |
| codegen/intrinsics.rs:58-240, 271-277 | 190 | S | Registry dispatch: `intrinsic_call` with the pristine guard | Callee identity under watchpoint | Already the guard half of GM. The arity truncation and fact seeding move to manifest attributes |
| codegen/intrinsics.rs:242-269; intrinsic_registry.rs:3-54, 114-119; objects.rs:374-378 | 91 | S | `console.*` becomes `dyn.print` with per-method argument kinds | Console identity, primitive arguments | Inlined console runtime plus kind facts; the console table becomes manifest data |
| codegen/mlir_text.rs:193-200; operators.rs:139-218; guards.rs:30-36; type_hints.rs:25-27; bigint.rs:15-17 | 94 | S | `string_bounds`: skip exception checks on bounded primitives | Kind plus length bound | Range facts as IR plus `nounwind` inference through inlined runtime code |
| codegen/classes.rs:486-505; objects.rs:182-186; expressions.rs:227-238 | 37 | S | `recv.arrayMethod()` becomes `array_method` plus `array_invoke` | Literal key, guarded identity | Inline cache plus devirtualization |
| codegen/objects.rs:175-200 | 26 | S | Slot and element hints on `object_get` | TS layout hints | Shape facts as IR; already general |
| codegen/private_async.rs:1-110; functions.rs:41-44 | 114 | S | Whole-program constant `console.log` plus one async IIFE becomes synchronous | Whole-program shape | Inlined async runtime plus a microtask model. Benchmark-shaped |
| codegen/async_functions.rs:105, 150-224 | 76 | S | `await f()` of a literal-returning async function | Callee identity, Promise watchpoint | Inline the callee and fold resolve-of-primitive under the watchpoint |
| codegen/intl.rs:21-87, 215-485 | 338 | S | Immediate `new Intl.X(lit).method(v)` lowered without a formatter object | Fresh object, literal options | Inlined constructor and method, SROA of the formatter, build-time option resolution |
| codegen/intl.rs:148-199; intl/locale.rs:1-137 | 189 | S | `Intl.Locale` properties and transforms | Fresh object | Allocation sinking plus build-time execution on a constant tag |
| codegen/intl/private.rs:1-206 | 206 | S | Private `NumberFormat` bindings | Non-escaping binding | Escape analysis plus constant option folding |
| codegen/intl/prototypes.rs:51-255 | 205 | S | `"lit".localeCompare`, `n.toLocaleString` and similar | Primitive prototypes unmodified | Prototype watchpoint plus inlined method |
| codegen/intl/locale_compare.rs:1-43 | 43 | S | `localeCompare` lookup and invoke | Unobserved prototypes | Inline cache plus identity guard |
| codegen/intl/number.rs:1-274; intl/digits.rs:1-214 | 488 | S | Literal NumberFormat and PluralRules options become an ICU skeleton | Constant options | Build-time execution of the runtime's option resolution. This is a hand port of runtime logic |
| codegen/intl/date.rs:1-277 | 277 | S | Literal DateTimeFormat options become a pattern | Constant options | Same |
| codegen/intl/{collator,plural,relative,display,list,segmenter,arguments}.rs | 476 | S | Per-service option compilers | Constant options | Same |
| codegen/dynamic_function/calls.rs:1-550 | 550 | S | `eval.call`, `Function.apply`, `Reflect.apply` forwarding with static lists | Callee identity, constant lists | Inlinable forwarders; the O rows then apply |
| codegen/graph/modules.rs:511-589 | 79 | R | `import.meta.*`, `require('x').p` and namespace members | Static module graph | Resolution, not specialization |
| codegen/regexp.rs:26-79; regexp/mlir.rs:1-144 | 198 | O | RegExp literals compiled to matcher functions | Constant pattern | Already staged compilation; stays |
| codegen/regexp.rs:81-258, 261; codegen.rs:213-219 | 186 | O | `new RegExp(p, f)` over finite constant sets | Finite value set | Value-set analysis plus guarded fan-out; stays as staging |
| codegen/dynamic_function.rs:1-1008; dynamic_function/source_arguments.rs:1-96 | 1,104 | O | AOT `Function` constructor | Constant source | Stays; its string inference could use a general constant-string analysis |
| codegen/eval.rs; eval/direct.rs; eval/script.rs; eval/variables.rs | 2,052 | O | AOT `eval` | Constant source | Stays (no interpreter by design) |
| codegen/text.rs:1-40 | 40 | – | TextDecoder label restriction (compile error for non-UTF-8 labels) | Constant label | Support restriction, not a fast path |
| codegen/intrinsics.rs:15-32 | 18 | – | Diagnostics for unknown `console.*` and `process.stdin` | – | Not a fast path |

Fact producers. These are not deleted: they feed facts. Under GM they emit IR facts instead of choosing code shapes.

| Location | Lines | Decides |
|---|---:|---|
| codegen/exceptions.rs:20-483 | 464 | Closed-world ErrorFlow (Error, BigInt, TextDecoder facts) |
| analysis/realm.rs:106-241 | 136 | `observes_realm`, which gates every unguarded intrinsic path |
| analysis/intl.rs:55-206; intl/prototypes.rs:33-49; intl.rs:201-213 | 182 | Intl and primitive prototypes unobserved |
| codegen/async_functions.rs:17-87 | 71 | Whether the async dispatcher is installed |
| codegen/stack_sites.rs:9-93, 121-135 | 100 | Whether stack sites are tracked |
| hints.rs; hints/{annotations,enums,properties,elements}.rs | 1,020 | TS predictions |
| codegen/private_properties.rs:1-170 | 170 | Private literal property flow |

## Backend (`crates/tsllvm-backend/cpp`)

| Location | Lines | Class | Specializes | Fact | What lets GM produce it |
|---|---:|---|---|---|---|
| lib/Dialect/Dyn/DynOps.cpp:78-121 | 44 | S | Folds `BinaryOp`/`UnaryOp` by calling `tsllvm_const_eval` | Constant operands | Build-time execution of `tsllvm_rt_binary_*` |
| DynOps.cpp:126-150 | 25 | S | Folds `Truthy`/`IsNullish` | Constant | Inlined `tsllvm_rt_truthy` plus constant folding |
| Dyn/MathFolding.inc:3-16 | 14 | S | Math on constants through `tsllvm_math_const_eval` | Identity plus constants | Build-time execution of the `MATH_ENTRY` body |
| DynOps.cpp:281-312 | 32 | S | Fresh literal `obj.k` forwarding | Fresh single-use literal | Allocator attributes plus SROA through inlined define/get |
| Conversion/ConsoleLowering.inc:20-79 | 60 | S | Preformat constant `console.*` lines through `tsllvm_console_format` | Constants, identity, no grouping writers | Split pure formatter from write, then run the formatter at build time |
| ConsoleLowering.inc:93-103 | 11 | S | One-argument `console_one` | Argument count | Inline the variadic entry plus SROA of the argument array |
| MathLowering.inc:1-108 | 108 | S | Inline scalar Math (`round`, `sign`, `fround`, `clz32`, `imul`, min/max, `llvm.*`) | Identity | Inlinable `tsllvm_rt_math_*` whose C bodies reduce to the same intrinsics |
| IntrinsicLowering.inc:5-24, 62-73 | 32 | S | Static intrinsic ID to entry symbol | Constant ID | Inlinable `switch(id)` dispatcher |
| ScalarLowering.inc:105-160 | 56 | S | `number_to_int32` fast path | Value range | Inlinable `to_int32` with the same split |
| ScalarBitwise.inc:1-57; ScalarBindings.inc:77-82 | 63 | S | Native i32 bitwise and ToInt32 of add/sub | Number kind | Inlined `binary_*_wide` plus tag assumes |
| ScalarBindings.inc:14-240 | 227 | S/L | Unboxed block arguments, constants and edges | Representation facts | Partly: box/unbox are bit operations InstCombine pairs, but phi retyping needs facts LLVM will not speculate |
| ScalarBindings.inc:249-302 | 54 | L | Native-typed cells and frame slots; int32-key `object_get` | Storage type, int32 key | Key part: range fact on inlined `object_get` |
| ScalarBindings.inc:303-333; ScalarLowering.inc:162-186 | 56 | S | Drop init/exception/hint checks; native truthiness | Ordinary, kind | Assumes on inlined checks |
| ScalarBindings.inc:335-398 | 64 | S | Native Number arithmetic and compares; string equality | Kind | Inlined operator entries plus tag facts |
| BinaryOperatorLowering.inc:1-12, 26-29; SlotFacts.inc:367-374 | 24 | S | `_string`/`_wide` entry variants | Kind | Inlined generic entry plus fact |
| GuardLowering.inc:30-81 | 52 | S | `NumberPair` guard folding, inline `fsub` | Kind | Inline tag compare plus assume |
| ObjectLowering.inc:17-55; LoweringRuntime.h:170-188; SlotFacts.inc:375-382 | 66 | S | Property entry selection (hinted, number key, literal cache) | Key, hints | Inlined IC runtime plus guarded shape facts |
| ArrayLowering.inc:1-63; ClosureLowering.inc:73-80 | 63 | S | Closed-world fresh-array method calls skip lookup | Closed world | Pristine flag as a constant global with no live writers (GlobalOpt) |
| KnownClosureTargets.inc:1-24; DynToLLVM.cpp:232-238; ClosureLowering.inc:84-90 | 38 | S | Direct closure-entry dispatch | Code pointer fixed at allocation | Inlined invoke plus invariant code field |
| ClosedCallInputs.inc:1-165; SlotFacts.inc:175-190 | 181 | S | Interprocedural argument facts | Complete caller set | IPSCCP/Attributor on internal functions, once closure entries are direct |
| NativeCallSignatures.inc:1-171 | 171 | S | Native private signatures plus `noundef`/`nonnull`/`range` | Joined facts | Attributes are already facts as IR. Retyping stays (ArgumentPromotion cannot retype i64 to double) |
| NativeStorage.inc:1-32 | 32 | S | Fuse cell allocation with its first write | Default never read | Allocator attributes |
| NativeStorage.inc:34-106; NativeStorageLowering.inc:1-44 | 117 | L | Native-typed cells and environment fields | Kind over all writes | Layout choice; stays |
| CaptureCopies.inc:1-141 | 141 | L | Capture by value | Stable binding | Closure conversion; stays |
| CellEscape.inc:1-84; PrivateSlotTbaa.inc:1-14; ValueLowering.inc:142-156 | 102 | S | Non-escaping cells to stack, `nocapture`, private TBAA | No escape | Attributor HeapToStack with an attributed allocator |
| PrivateObjectFields.inc:1-114 | 114 | S | Scalarize a single-field private literal | Fresh local object | SROA through the runtime object model; unlikely without fixed layouts |
| PrivatePackedArrays.inc:1-178; SlotFacts.inc:218-219 | 180 | S | Small int32 array literals to allocas | Fresh array, int32, bounds | Heap-to-stack plus SROA with bounds facts; unlikely |
| Int32Loops.inc:1-274 | 274 | S | Guarded i32 loop version with overflow resume | Int32 range | Guarded residualization; IndVarSimplify does not do this |
| StableOwnData.inc:1-97 | 97 | S | Repeated constant-key reads under one stable proof | Frozen field | Inlined `object_get` with accurate memory effects plus a guard, or `!invariant.load` |
| BigIntLowering.inc:9-16 | 8 | S | Small BigInt literal immediate | Constant | Build-time execution |
| ArgumentLowering.inc:14-33 | 20 | S | Inline `tsllvm_rt_arg` | – | Inline `tsllvm_rt_arg` |
| ClosureLowering.inc:91-95; HeapSafepointAnalysis.inc:156-166, 218-219, 292-294 | 21 | S | Generator `.next/.return/.throw` resume entry | Literal name | Guard plus devirtualization |
| IntlLowering.inc; Intl{Number,Date,Plural,Relative,Locale,Segmenter,List,Display}Lowering.inc | 831 | S | Per-service en-US, skeleton and at-locale entries | Constant options and locale | Build-time option resolution; direct calls let GlobalDCE prune providers |
| Transforms/StackGuards.cpp:22-98 | 77 | S | Stack guards only in reentrant functions | Call graph | Generic SCC analysis |
| LlvmPipeline.cpp:384-542 | 159 | S | One guard per call-graph cycle | Whole program | Dedicated cycle cover; stays |
| LlvmPipeline.cpp:319-382, 544-696 | 217 | S | Stack guard expansion and placement | Whole program | Partly: inlined guard gives the compare; removal stays |
| LlvmPipeline.cpp:103-137, 823-840 | 53 | R | Link features and realm roots become constants | Link demand | Already generic (facts as constant globals) |
| LlvmPipeline.cpp:139-163, 809-810; RegExpReachability.inc:1-31 | 58 | R | Keep the RegExp compiler only if observable | Closed world | Property-level reachability |
| LlvmPipeline.cpp:212-215, 786-793 | 12 | – | x86-64-v2 default CPU | Target policy | Not a JS fact |
| LlvmProviderDemand.inc:1-104; LlvmPipeline.cpp:760-767 | 112 | R | Locale providers installed on demand | Demand | Eager realm init forces injection |
| LinkDemand.inc:1-80; LlvmPipeline.cpp:744-755, 861-866 | 98 | R | Fast-float parser only for non-constant input | Constant arguments | Build-time evaluation of constant parses plus DCE |
| LinkDemand.inc:82-503 | 420 | R | Temporal, realm family and provider demand | Closed world | Realm snapshot plus property-level DCE |
| ProgramReachability.inc:1-321 | 320 | R | Realm binding reachability | Literal keys | Same |
| DateLocaleReachability.inc:1-143 | 143 | R | Date locale provider demand | Literal names | Same |
| IntlReachability.inc:1-39 | 39 | R | Normalization tables | Literal keys | Same |
| PrimitiveLocaleReachability.inc:1-328 | 328 | R | Primitive locale provider demand | Key spelling bounds | Same |
| Transforms/EntrySlots.cpp:20-86 | 67 | S | Localize globals used only in `tsjs_main` | Runs once | GlobalOpt localizes globals of a `norecurse` main |

## Runtime (`runtime/`)

| Location | Lines | Class | Specializes | Fact | What lets GM produce it |
|---|---:|---|---|---|---|
| console/tsllvm_console_compiler.c:4-39 | 36 | S | Host `ts_constant` to `tsv` marshalling | Primitive encoding | Running the runtime bitcode itself at build time |
| console/tsllvm_console_compiler.c:42-87 | 46 | S | `tsllvm_const_eval`: `strcmp` tables of operator entries | Pure on primitives | Build-time execution, or inlining plus constant folding |
| console/tsllvm_console_compiler.c:89-108 | 20 | S | `tsllvm_console_format` | Deterministic formatting | Build-time partial evaluation of `format_console` up to the write |
| console/tsllvm_console_compiler.c:110-142 | 33 | S | `tsllvm_math_const_eval` | fdlibm is bit-identical; `pow` only through `js_pow_exact` | Build-time execution of fdlibm bitcode, with the target's `pow` excluded |
| tsllvm_rt.c:255-291, 55-66 | 37 | S | Console-compiler heap shim | Host evaluation | Not needed when evaluation runs the real runtime |
| abi/tsllvm_intrinsics.def:470-483 | 14 | S | `CONSOLE(...)` effect and specialization columns | Effects | Emit as IR attributes or metadata |
| abi/tsllvm_intrinsics.def:516-553 | 38 | S | `MATH_METHOD` scalar-lowering column | Purity | Redundant once Math entries inline |
| abi/tsllvm_intrinsic_entries.def:1-27; core/tsllvm_registry.c:222-235 | 41 | S | `BUILTIN_ENTRY` direct adapters | Pristine identity | Devirtualize `fn->code` under a guard |
| core/tsllvm_registry.c:131-220 | 90 | S | Console per-method dispatch switch | Pristine console | One inlined `format_console` with constant method |
| console/tsllvm_console.c:569-606 | 38 | S | `console_one` per-kind printer | Kind | Inlined `format_args` with `count == 1` |
| core/tsllvm_element_hints.c:2-22 | 21 | S | `get_elements_hinted` | Predicted kind | Inlined `object_get` plus kind guard |
| objects/tsllvm_dense_access.c:1-67 | 67 | S | Number and int32 key get/set variants | Key representation | Inlinable `object_get` with a range fact |
| objects/tsllvm_literal_access.c:1-139 | 139 | S | Per-site literal inline caches; a separate `tsllvm_rt_object_get_hinted` entry for TypeScript slot hints | Immutable shape IDs | A run-time cache; legitimate. Its guard could become IR shape facts. **Kept:** the hinted entry. Passing the hint as a constant argument of the split generic entry left annotated Octane Richards (jsc) 7.7% behind erased in CI ([#1056](https://github.com/Rajaniraiyn/tsllvm/pull/1056)). Blocker: the hint branch stays in the shared out-of-line rest when IPSCCP cannot fold it. |
| objects/tsllvm_property_plan.c:1-103 | 103 | S | One-word plans and the shared read table | Immutable shapes | Same |
| objects/tsllvm_stable_own_data.c:1-33 | 33 | S | Stable own data snapshot | Frozen value | `!invariant.load` or a guard in IR |
| objects/tsllvm_objects.c:1302-1333; tsllvm_rt.c:400-416 | 49 | S | `invoke`, `invoke_inline`, `invoke_known` | Known entry | One inlinable invoke plus guarded devirtualization |
| arrays/tsllvm_array_methods.c:988-1024 | 37 | S | `array_method`, `_direct`, `_invoke` | Pristine method | Same |
| tsllvm_rt.c:1032-1087 | 56 | S | `binary_add` and `_add_string`; `NUMERIC_BINOP` pairs | Operand kinds | Already the inlinable shape; `_add_string` becomes a fact |
| numbers/tsllvm_bitwise.c:1-35; tsllvm_rt.c:927-951 | 60 | S | `_wide` and `to_int32` variants | Range | Range facts on inlined `to_int32` |
| tsllvm_rt.c:541-559 | 19 | S | Lazy literal string caches | Immutable literals | Build-time `tsstr` materialization (`STATIC_STR`) |
| async/tsllvm_generators.c:225-228 | 4 | S | Misplaced number box/unbox | – | Header `RT_INLINE` |
| binary/tsllvm_binary.c:968-978 | 11 | S | `f64_span` borrow | No reentry in region | Inlined typed-array load plus LICM with `nosync`/`nofree` facts |
| strings/tsllvm_string_concat.c:1-63 | 63 | S | Buffer-backed concatenation, `getenv` cached in TLS | Left-prefix append | Run-time representation; the `getenv` makes `binary_add` opaque |
| arrays/tsllvm_array_elements.c:3-176 | 174 | L | Per-representation dense elements | Elements kind | General representation |
| numbers/tsllvm_math.c:191-254 | 64 | S | Math policy macros, `math_variadic` function pointer | Constant per instantiation | Folds after inlining |
| heap/tsllvm_heap.c:223-273 | 51 | L | Bump allocator fast path | Size class | General; missing allocator attributes |
| core/tsllvm_registry.c:123-129; objects/tsllvm_watchpoints.c:1-43 | 50 | L | `intrinsic_pristine` and watchpoint lists | – | The guard primitive itself |
| core/tsllvm_*.c (58 `TSLLVM_CONSOLE_COMPILER` guards in 22 files) | 58 | S | Host build of the runtime for compile-time folding | – | Gone with build-time execution of the bitcode |

## Transparency of the runtime to LLVM

The runtime is compiled with `clang -O2 -ffp-contract=off -ffunction-sections -fno-exceptions` to bitcode, one unity unit per value encoding (`crates/tsllvm-backend/build/runtime.rs:204-241`). It is linked into the program module before the O2 pipeline runs. There is no `-fno-builtin`, so LLVM may fold recognized libm calls with the host library.

Opaque dispatch on hot paths:

- `enter_callable_at` (`tsllvm_rt.c:404-405`) calls through `fn->code` for every JS call that is not `invoke_known`.
- `tsllvm_rt_call_in_realm` (`noinline`, :395).
- Class construct and code pointers (`objects/tsllvm_classes.c:487-489`).
- Namespace readers and getters in `get_own` (`objects/tsllvm_objects.c:329-333`).
- Compiled RegExp matchers (`regexp/tsllvm_regexp.c:563`).
- Generator and async resume (`async/tsllvm_resume_frame.c:38`).
- Promise reactions and job dispatch (`async/tsllvm_promises.c:76`, `core/tsllvm_dispatch.c:53-110`).

Attributes in runtime sources:

- Declared:
  - `pure` on 3 functions.
  - `const` on 3.
  - `malloc` on 1 (`xcalloc`).
  - `alloc_size` on 3.
  - `returns_nonnull` on 3.
  - `RT_COLD` (`cold noinline`) about 63 times.
  - `RT_INLINE` (`always_inline`) 68 times.
- Never declared: `memory(...)`, `nofree`, `nosync`, `leaf`, allocator kind or family.
- The manifest (`RuntimeAbi.td`, 480 entries) carries attributes on about 17.
- Everything else is what LLVM infers after linking.

The main allocator `heap_alloc_layout` (`heap/tsllvm_heap.c:244`) is `always_inline returns_nonnull assume_aligned`. It has no `malloc`/`allocsize`/`allockind`, so fresh objects are not known to be non-aliasing and dead allocations cannot be removed. It writes the page globals and debt counters.

Exceptions use a sentinel return (`TSV_EXCEPTION`, about 1,845 uses) plus a thread-local pending value written by the cold `tsllvm_rt_raise`. Any helper that can throw therefore writes memory as far as LLVM can tell. Slow paths are split into `RT_COLD` functions, so an inlined fast path stays clean.

Global state reached by otherwise pure helpers:

- Lazy realm initialization inside every property lookup (`init_function` and `materialize_native`, `objects/tsllvm_objects.c:327-350, 687-744`).
- Inline-cache writes (`property_plan.c:56, 101`; `objects.c:400`).
- Lazy literal caches.
- The `getenv`-backed string-buffer switch on `str_concat`.
- The `active_realm` global.
- Allocator debt counters.

LLVM cannot infer `memory(read)` for any `[[Get]]`.

The census confirms these as blocker classes on real call sites.
