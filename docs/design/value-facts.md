# Value facts across tsllvm

Attach facts to the shared core's SSA values, logical slots, allocation identities and access plans. Each consumer asks what holds at its program point and, for memory, which storage and lifetime it holds for. A hint chooses where to try a specialization. A proof or a successful predicate licenses it. Keep the generic path as compiled JS semantics, including completion and ownership edges. This extends the [shared core](unified-core.md), [execution substrate](execution-substrate.md) and [project principles](../principles.md).

## Implementation on main

`SlotFacts.inc` derives initialization and representation facts after
promotion. Current consumers include lexical reads, capture-copy selection,
native bool/Number/String storage and counted Number loops. The int32 loop
version transfers the pre-iteration state to compiled f64 on overflow.
The opt-in `int32-loop-multiply` lowering option extends the same version
to exact signed multiplication. `llvm.smul.with.overflow` supplies the
product and the overflow bit. A zero product with opposite operand signs
also resumes the f64 loop so JavaScript observes negative zero. The
existing exact-int32 proof excludes incoming NaNs and negative zero.
Inputs that need coercion stay on the generic compiled path.
TypeScript predictions still need representation checks. A bounded synchronous leaf with a
Number return prediction can dispatch at entry to a private f64 function
for a pure arithmetic expression over Number-predicted parameters. The
compiled boxed body handles guard misses. The native function uses ordinary
IEEE-754 operations and boxes its result at the JS ABI boundary.
[#46](https://github.com/Rajaniraiyn/tsllvm/pull/46),
[#54](https://github.com/Rajaniraiyn/tsllvm/pull/54),
[#59](https://github.com/Rajaniraiyn/tsllvm/pull/59),
[#82](https://github.com/Rajaniraiyn/tsllvm/pull/82),
[#91](https://github.com/Rajaniraiyn/tsllvm/pull/91),
[#94](https://github.com/Rajaniraiyn/tsllvm/pull/94)

Binding-slot topology records reaching writes separately from the facts about
their stored values. Native call ABI specialization preserves address uses
and inserts only pure boxes and unboxes. Keep the topology and solve value
facts again against the current operands. Capture copying changes cell and
environment topology, so rebuild it before the next solve.
Both rewrites preserve the executable CFG. For explicit control flow, carry
executable block and edge proofs from the first solve to later value solves.
Operations with region successor mappings still use the full analysis.

The same solver follows inputs across closed native call boundaries. An
ordinary closure entry can join each argument across its direct invocations
when every allocation and use of the function object is accounted for.
Missing arguments contribute `undefined`. A callable used as a value or
published through its own entry keeps the generic argument facts. These
proofs let the existing slot analysis join a factory's numeric initializer
with writes through the captured cell and choose native storage.

A successful probe for a nonconfigurable, nonwritable own data slot on a
nonextensible ordinary object yields a permanent value fact for that
receiver and key. The first probe must dominate all reused reads. A compatible
definition can only provide SameValue, so reentry cannot invalidate a hit.
On a miss, each site's generic lookup retains its effects. The option
`-C stable-own-data=off` exercises that path. A class or interface declaration can
predict a shape slot by field order. The literal access cache checks the
current shape and verifies the key and ordinary data descriptor before
seeding a plan from the predicted slot. `readonly` and `as const` also
nominate this slot for the stable-own-data probe. The runtime still needs
the integrity and descriptor proof before reusing a value across effects. Numeric array annotations and numeric
`as const` tuples also nominate dense element reads. A hit needs a valid own
index and a numeric representation. Typed-array reads check the actual
element kind, numeric index and current view bounds before loading. The
ordinary lookup path handles wrong brands, keys, storage or descriptors. Ambient enum annotations
can nominate the common primitive category of their declared members.
This is a prediction at the use site. Erasing the declaration does not
construct a runtime enum or validate the supplied value.
[#45](https://github.com/Rajaniraiyn/tsllvm/pull/45),
[#98](https://github.com/Rajaniraiyn/tsllvm/pull/98)

LLVM lowering applies the runtime's TBAA family to binding slots only
after proving the cell stays private. Runtime effect attributes carry
through the precompiled-runtime import path even when a helper body
cannot be imported. A clobber-free loop can then hoist a watchpoint
load. Unclassified accesses retain ordinary alias behavior.
[#307](https://github.com/Rajaniraiyn/tsllvm/pull/307)

## Starting points in the compiler

| Area | Existing producer or consumer |
|---|---|
| Bindings and closures | Oxc mutation and capture analysis chooses cells for bindings that can change or be observed before initialization. The emitter handles lexical checks and assignment. Direct cells already implement promotion interfaces. [closures.rs:180](../../crates/tsllvm-frontend/src/codegen/closures.rs#L180) · [codegen.rs:499](../../crates/tsllvm-frontend/src/codegen.rs#L499) · [codegen.rs:1234](../../crates/tsllvm-frontend/src/codegen.rs#L1234) · [DynOps.td:109](../../crates/tsllvm-backend/cpp/include/tsllvm/Dialect/Dyn/DynOps.td#L109) |
| Objects and function values | Runtime shapes describe named fields and their representations. Adding or widening a field can move storage or enter dictionary mode. The own-read IC checks shape, key and slot. Prototype lookup and accessor invocation take the semantic path. A native closure has an entry and captures alongside its ordinary object surface. [tsllvm_objects.c:6](../../runtime/objects/tsllvm_objects.c#L6) · [tsllvm_objects.c:210](../../runtime/objects/tsllvm_objects.c#L210) · [tsllvm_objects.c:250](../../runtime/objects/tsllvm_objects.c#L250) · [tsllvm_objects.c:687](../../runtime/objects/tsllvm_objects.c#L687) · [tsllvm_rt.c:234](../../runtime/tsllvm_rt.c#L234) |
| Effects and control | The frontend already propagates call and exception flows and emits finally dispatch with a saved completion. The current synchronous ABI raises through a return sentinel and a TLS payload. Lowered memory effects must include that state. [exceptions.rs:160](../../crates/tsllvm-frontend/src/codegen/exceptions.rs#L160) · [exceptions.rs:340](../../crates/tsllvm-frontend/src/codegen/exceptions.rs#L340) · [exceptions.rs:386](../../crates/tsllvm-frontend/src/codegen/exceptions.rs#L386) · [tsllvm_rt.c:131](../../runtime/tsllvm_rt.c#L131) |
| Hints and encodings | Rust collects scalar predictions from oxc annotations and assertions, with optional checker predictions by byte span. Number-hinted subtraction emits a representation predicate around its native path and compiled generic miss. Slot facts can discharge the predicate for operands already proved to be Numbers. Both paths support NaN-box and JSC-style encodings. [annotations.rs](../../crates/tsllvm-frontend/src/hints/annotations.rs) · [type_hints.rs](../../crates/tsllvm-frontend/src/codegen/type_hints.rs) · [GuardLowering.inc](../../crates/tsllvm-backend/cpp/lib/Conversion/GuardLowering.inc) |
| Built-ins | The emitter recognizes direct console calls. Lowering folds constant formatting using the runtime formatter, and still emits the write to the appropriate stream. The shared intrinsic registry now connects this recognition with binding and method-identity predicates. [codegen.rs:1290](../../crates/tsllvm-frontend/src/codegen.rs#L1290) · [ConsoleLowering.inc:28](../../crates/tsllvm-backend/cpp/lib/Conversion/ConsoleLowering.inc#L28) |

## 1. Domains and evidence

An exact signed int32 can cross a CFG join in native SSA when every incoming
edge supplies that range. For Number bitwise conversion, an exact i32-to-f64
conversion also witnesses the low word, including the unsigned result of
`>>>`. Two such words can be added or subtracted exactly in f64, so a subsequent
bitwise conversion can use the corresponding wrapping integer operation.
Other consumers still receive the full Number.

An exact signed int32 also carries a property key directly to the indexed
access helper. The fast path requires a nonnegative key and a present own
dense element. The miss boxes the same Number for ordinary lookup or
assignment, preserving prototype and exotic behavior.

When a dense array with holes needs more capacity, the runtime checks the
presence bitmap against the prospective extent. Repeated low-density
growth uses the existing indexed dictionary. Compiler layout facts still
require their ordinary guards on each observable access.

Private entries with only direct callers can use a native result when the
shared facts agree on a representation across returns and the function has
no exceptional exit using the boxed sentinel. Recompute the facts after
changing the signature so callers can consume that result in native SSA or
box it at a JavaScript boundary.

Use a product of small domains with conservative reductions between them. Unreachable is bottom. Unknown is top for each projection. At control-flow joins, union possible states, intersect guarantees and widen bounded sets or ranges when a budget is exhausted. A guarantee can survive a join when every executable predecessor establishes it, even if they establish it by different proofs. A fact about a particular memory projection also needs a single valid access plan at the join. Treat TS and profile predictions as separate inputs to the cost model.

| Projection | State and merge |
|---|---|
| Initialization and binding | Track possible uninitialized and initialized states. Keep immutable-after-init, mutable, and read-only alias as binding contracts. Track known current value and never-written-after-initialization separately. `const` fixes the binding after initialization and throws on reassignment. `let` starts in the TDZ. `var` starts initialized to `undefined` unless declaration instantiation supplies or preserves another value. Script global `var` can refer to a global object property. A new loop binding has a distinct logical identity. |
| Modules | A resolved import aliases the exporter cell and cannot write through that alias. An exported `let` or `var` can still change, and reads in cycles can reach the TDZ. An exported `const` can be forwarded after initialization with module-instance and ordering proof. Keep namespace exotic behavior and CJS synthetic export snapshots as distinct access plans. |
| Own descriptors and integrity | Track presence, data/accessor kind, descriptor bits and object integrity independently. For ordinary objects the guaranteed integrity levels form `frozen ⇒ sealed ⇒ nonextensible`. Nonextensibility alone leaves existing properties subject to their descriptors. A non-writable configurable data property can be redefined. A nonconfigurable writable data property can still change value and can become non-writable. Both bits false on an own data property imply language-level value stability after the transition. They say nothing about the address of its storage. |
| Value and graph stability | Track primitive payload, immutable data slot, stable object identity, and a closed immutable graph independently. Strings are immutable sequences of UTF-16 code units even if native backing memory needs lifetime management or mutable caches. A function's known entry, captured values or cells, and object properties are separate facts. Freezing the function's own surface leaves its captures, referenced objects, and executable effects governed by their own contracts. |
| JS type, representation and nullability | Use a semantic type bitset for Number, BigInt, String, Boolean, Symbol, Undefined, Null and Object, with object kind, callability and constructability refinements. Refine by null/undefined tests and optional-chain edges. Keep TDZ, holes and exceptional sentinels in the domains of their respective protocols. Track exact shape or a bounded shape set, and representation separately, such as boxed value, unboxed i32/f64, decoded string pointer or shape-projected slot. An integral JS Number can already be stored as f64. A frozen own Number does not determine whether its shape elsewhere uses a boxed slot. |
| Numeric range | Track integer intervals with a bounded representation and widening at loop heads. Add useful symbolic bounds such as index below a particular length, tied to the length's stability. For Number, keep NaN, infinities, negative zero, integrality and exactness as independent refinements. `x - x` depends on finite-number proof. Signed overflow flags or integer arithmetic require a proof for the native operation and preservation of JS rounding and signed zero. BigInt has distinct arithmetic and abrupt cases. |
| Escape, ownership and uniqueness | Track where an identity or address can reach (return, capture, heap, host, another activation or resume, observation), independently of who owns a live reference. Ownership can be owned, borrowed from a known live root, or persistent. Prove exclusive access or reuse from live aliases, escape and lifetime. A single owning reference can coexist with borrows. A nonescaping capture can still alias a mutable cell. |
| Aliasing | Use bounded may-point-to sets for allocation identities, cells and access paths, with offsets and byte extents where known. A singleton can support a must-alias relation, and all-path disjointness can support a no-alias relation. Widen to unknown on unmodeled escape. Distinguish allocation instances across loop iterations and calls. Shape equality alone says nothing about object identity or disjointness. |
| Effects | Summarize reads, writes, allocation/free, escape, throw, possible divergence, synchronization, reentry, callbacks, suspension/publication, and host observation, I/O or other nondeterminism. Include affected storage, such as a specific cell, reachable fields, runtime headers, TLS, or unknown memory. Union possible effects at joins. Ask whether a particular rewrite can discard, duplicate, delay or move an operation given its effects and result identity. An unused result alone cannot justify dropping a potentially throwing getter. |

Facts come from three sources.

- **Language contracts and executed operations.** The frontend records binding declarations, lexical initialization operations and literal types. A successful intrinsic freeze of a supported ordinary object establishes a postcondition on the normal edge after resolution of the current callee. Executing a lookup, descriptor check or representation test can also establish a fact. Record the exact subject and scope. [ECMA-262 Environment Records](https://tc39.es/ecma262/2026/multipage/executable-code-and-execution-contexts.html#sec-environment-records)
- **Analysis.** SSA, alias, effect and semantic-link proofs can show that an ordinary writable slot or `let` is never written again after initialization. Such a proof can forward a value. Reflection still sees the original descriptor, and a `let` assignment retains its original semantics. Closed world means all relevant writers and entry points have been accounted for, including reentry and published jobs.
- **Predictions.** TS annotations, `as const`, `readonly` and profile observations of types, callees or shapes nominate candidates. Untyped JS starts with semantic facts and whatever analysis or guards derive. Predictions can be wrong, including assertions and values crossing module or JS boundaries. A local test creates a guarded proof on its success edge. A watchpoint establishes a dependent proof only until an intersecting invalidation is possible. No prediction changes diagnostics, coercion or runtime write policy. A checked source-level FFI ABI contract is handled at its boundary. [Verified tsrs report](../../research/verified/10-js-ts-projects.md#1-oxc-projecttsrs-priority)

A deep-frozen graph proof needs stable edges and immutable observable state across the reachable graph relevant to the optimization. Define the candidate graph over backing storage and include observable prototype, private, internal and host state when the proposed use can reach it. A first admissible class is ordinary data records with stable own slots and only primitives or other admissible nodes, with prototype dependencies discharged or represented separately. An accessor can read mutable state, a frozen Map can still mutate entries, and a frozen function can update captured state. All require their own effects. Graph storage immutability, identity, and eligibility for cross-isolate byte sharing remain distinct proofs.

## 2. From frontend to machine IR

The frontend selects branches with boolean literal tests before lowering
their bodies. Parsing and declaration analysis still cover the source tree,
so dead branches keep their syntax checks and declaration semantics.

1. **Emit contracts.** Rust emits semantics-bearing descriptors on declaration, initialization and allocation operations and on logical slots. Keep `dyn.type_hint` and hint attributes as advisory. Use a small C++ op interface for transfer behavior and generic slot and layout interfaces for storage. Model precise reads and writes with MLIR resources and alias queries. Keep generic property access and calls conservatively effectful until resolution. Solvers derive optimization facts in memory, indexed by SSA value or by program point and logical location. Avoid durable attributes that can silently outlive the analysis when rewrites clone or move ops.
2. **Solve SSA and memory together.** Sparse forward dataflow computes value sets and refinements across executable edges and promoted locals. Point-sensitive storage state tracks initialization, access plans and last known values, with strong updates only for a single definite location. Escape/liveness and borrow analysis supply allocation, cleanup and frame decisions. When a pass materially rewrites the CFG, storage or calls, update or rerun the affected analyses. A `!dyn.value` can stay boxed in the generic IR while the facts select an unboxed SSA version; an interface and typed operands carry checks and representation into conversion. [LLVM 23 MLIR dataflow tutorial](https://github.com/llvm/llvm-project/blob/f4215f9f611b0561ba3e66f571e29daefa20ab89/mlir/docs/Tutorials/DataFlowAnalysis.md)
3. **Link summaries.** Add finite projections to the shared semantic-link summary keyed by stable symbols and descriptor families. Record input requirements, returned facts and their input dependencies, possible targets, separate normal and abrupt effects, cell/region reads and writes, capture and ownership, publication and resume edges, and consumed predicates. Substitute formal regions with caller may-alias sets. Across recursive SCCs, use conservative widening and distinguish external entries from known callers. Cache summaries with the semantic target, ABI/encoding where relevant, IR and summary version, and dependency keys. Open imports, host callbacks, opaque FFI and unresolved calls widen reachable state and effects. Linker-proved facts may delete guards only within the world they cover. [Shared semantic link view](unified-core.md#5-one-semantic-link-view)
4. **Invalidate through the common mutation paths.** A store kills intersecting content facts even when its shape stays the same. Layout changes include representation widening, add/delete, descriptor changes, integrity transitions, elements changes and dictionary migration. Kill stale projections and issue the new layout on a proven normal successor. Freezing can leave the semantic value of a slot intact while replacing its layout and address. Prototype mutation invalidates dependent inherited and negative lookup plans. Replaceable global/intrinsic facts depend on the relevant binding and lookup chain. Use realm/isolate watchpoints where proof cannot discharge them, invalidating before reentry can observe the mutation. Dependency versions must never wrap into validity. Reuse or deallocation kills the old native lifetime and projections regardless of address reuse.
5. **Carry facts through execution and lowering.** Normal, throw and resume edges carry their own facts. An operation that mutates and then throws may leave writes on the abrupt edge. On suspension, keep immutable SSA bits with the appropriate owned spills and re-establish mutable world facts after admission, unless privacy and effects prove preservation. A stale property-slot pointer cannot be carried across an unproven call or suspension. Select direct slots, scalar or packed layouts, checked conversions and native call targets in `dyn`. Lower with the target value-encoding table and retain only the verified native contracts on emitted LLVM dialect ops. Guard failure receives the already-evaluated operands, receiver, completion state and owned live values. Resume at the original semantic point without repeating getters, arguments or other observable effects. [Shared predicates](unified-core.md#3-predicates-guard-native-specializations) · [Suspend and resume lowering](execution-substrate.md#3-ir-and-native-lowering)

For an own-data load, a shape check can establish offset and field representation. It cannot establish a particular field value across instances. Repeated value loads can use the alias/effect proof for that receiver and slot. If a call can overwrite the field, repeat the load. If it can widen the representation or move backing storage, recheck the access plan before taking a fresh address. This same lookup proof lets an IC cache a target for a replaceable built-in. For `console.log(arg())`, preserve lookup before argument evaluation. If the fast branch has resolved the original function, replacement by `arg()` affects future lookups. It does not change the function already selected for this call. Follow the same rule for user methods and preserve `this`.

The shaped own-property plan keeps the field index, representation and
descriptor flags in the same word as the shape ID. A successful shape check
validates those facts without rereading the shape table. Read the receiver's
current slots after the check. A write still requires an ordinary writable
field, representation compatibility and no watchpoints on the receiver.

An ordinary literal with one statically named own data definition can be
represented by a promoted slot when every use of the allocation is a load or
store of that same field. Preserve the initializer's position and repeat it
on each execution. Unknown keys, descriptor changes, calls receiving the
record and other observable uses retain the ordinary allocation and lookup.

A private direct-call formal borrows a cell when its transitive uses are
loads, stores or forwarding to another proved private formal. Export that
proof as LLVM `captures(none)` and include parameter `readonly` when no
reachable use stores through it. The same escape proof keeps the allocation
in the owning activation. Two borrowed formals can still refer to the same
cell.

## 3. LLVM contracts

The native ABI for private calls exports `noundef` once all sources supply
ordinary initialized values, including when mixed kinds keep the boxed ABI.
Exact int32 intervals and known Boolean constants export half-open LLVM
ranges. A decoded String pointer is nonnull. With the runtime target layout
available, it also supplies a minimum `tsstr` extent and the alignment of
its pointer fields. The extent counts the fields and allows for extra
padding. Exception sentinel branches carry cold-edge weights independently
of these facts.

`-C llvm-facts=check` replaces the decoded String argument and result
attributes with explicit nonnull and alignment checks at function entry
and before each normal return. A failed check calls `llvm.trap`. Both
encodings produce native pointers at these boundaries, so the checks
operate on the same representation in either build. With the default
`-C llvm-facts=off`, the attributes go to LLVM as usual.

Null and the alignment mask are properties of the pointer's address.
Checking them can use pointer equality and low bits without reading the
object. Allocation extent, lifetime and provenance still require
translation validation of the decoded String producer and each use of
`dereferenceable`. For example, a literal's boxed payload comes from the
runtime's aligned `tsstr` allocation. NaN-box decoding clears the tag
bits and JSC decoding takes the untagged word directly, so both recover
the allocation's address. A private identity return preserves that
pointer and its extent. LLVM `noundef` also requires validation of the
producer because a comparison cannot report poison reliably. Private
slot TBAA and any future scoped alias facts need validation across all
potentially aliasing accesses.

Intrinsic watchpoint and Number-pair guard branches favor the success edge.
Entry heap polls favor resuming without collection. These 2000-to-1 weights
express expected frequency. Both successors remain available, and an
existing branch weight takes precedence. The `cold-path-weights=false`
lowering option disables these hints.

Literal property caches favor a matching read or write access plan. Miss
thunks call the ordinary property helpers and retain the full lookup and
mutation semantics. The C definitions select the cold calling convention.
Before LLVM linking, the backend matches generated heap-poll calls to the
convention on the runtime definition.

The per-compilation `hot-cold-splitting` setting lets LLVM outline cold
regions after optimization and inlining. It is opt-in while measuring the
effect of outlining on throughput and executable size.

The table uses LLVM 23 at `f4215f9f611b`, the release-branch snapshot in [verified report 11](../../research/verified/11-llvm-mlir.md). Read the contract in the LangRef and check the LLVM dialect exporter as well as the op definition. Lower to ordinary native loads and calls first. Add a contract only when the proof covers the exact instruction, pointer, call boundary and lifetime.

| Contract | Required proof and intended use | LLVM dialect and translation in 23 |
|---|---|---|
| Constant globals | Emit statically initialized, permanently read-only bytes as globals for strings, descriptors and eligible frozen payloads. On ELF these can land in `.rodata`, or relocation-bearing data can become read-only after relocation. Keep mutable RC, cache state and realm-dependent shape/prototype data in separate storage. Preserve identity of separately created objects and allocate per execution when identity is fresh. Use `unnamed_addr` only where address identity is immaterial. | Native `llvm.mlir.global constant`, with linkage, section and optional `unnamed_addr`. [LangRef global variables](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#global-variables) · [LLVMOps.td:1380](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/include/mlir/Dialect/LLVMIR/LLVMOps.td#L1380) |
| `!invariant.load` | The bytes must hold the same value whenever the location is dereferenceable. Start with permanent read-only storage. A JS freeze after writes, a const initialization store into an already accessible cell, or a shape guard over mutable storage supplies a weaker statement. Keep ordinary loads in those cases. | `llvm.load invariant` emits the metadata. [LangRef:8563](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L8563) · [LLVMOps.td:380–445](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/include/mlir/Dialect/LLVMIR/LLVMOps.td#L380-L445) |
| `!invariant.group` | Group only loads and stores proved to agree through the same LLVM pointer identity. A later phase can consider a distinct post-init or post-freeze pointer produced with `llvm.launder.invariant.group`. Every annotated access must use the correct phase pointer, and no path may use a stale group after relevant mutation or reuse. Launder still aliases the same storage. Strip group information for address observations as required by LangRef. Rechecking a shape alone cannot establish this value agreement. | `invariant_group` on LLVM dialect load/store and `llvm.intr.launder.invariant.group` / `llvm.intr.strip.invariant.group` have native exporters. Defer group annotations until phase-pointer lifetime is explicit. [LangRef group](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L8592) · [LangRef laundering](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L26432) · [LLVMIntrinsicOps.td:410](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/include/mlir/Dialect/LLVMIR/LLVMIntrinsicOps.td#L410) |
| `memory(...)`, `readonly` and `readnone` | For functions use `memory(read)`, `memory(none)` or precise locations such as `memory(argmem: read)` when the lowered body and transitive calls justify them. The pointer parameter forms `readonly` and `readnone` constrain accesses through that pointer and carry no whole-object immutability claim. A JS function with no surface writes can still update RC, caches, TLS, jobs, or host state. Model those effects before attaching native attributes. | Native `memory_effects` on `llvm.func` and `llvm.call`. Pointer contracts use `llvm.readonly` / `llvm.readnone` in argument dictionaries. `llvm.invoke` has argument/result dictionaries but lacks the same typed function-style `memory_effects` field. Start with proven callee attributes. Use a hook only if invoke-site precision is needed. [LangRef function attributes](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#function-attributes) · [LLVMOps.td:730–875](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/include/mlir/Dialect/LLVMIR/LLVMOps.td#L730-L875) · [AttrKindDetail.h:28–55](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/lib/Target/LLVMIR/AttrKindDetail.h#L28-L55) |
| `nofree`, `nosync`, `willreturn` | Prove the individual LLVM contracts. Function `nofree` protects allocations existing before the call from deallocation by the call. RC release and callbacks demand particular care. `nosync` requires no disallowed synchronization, including transitive runtime work. `willreturn` needs its control-flow contract on every invocation it annotates. A memory-free function can still diverge. Keep JS throw tracking independent of LLVM unwinding. | Function-level `passthrough = ["nofree", "nosync"]` maps recognized spellings to real enum attributes. Use typed `will_return` on func/call. Use callee facts first and a typed translation hook if call-site-only `nofree` / `nosync` or invoke attributes are needed. [LangRef:2386](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L2386) · [LangRef:2483](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L2483) · [ModuleTranslation.cpp:1121–1155](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/lib/Target/LLVMIR/ModuleTranslation.cpp#L1121-L1155) |
| `noalias`, `!alias.scope` and `!noalias` | For arguments, prove the based-on and modifying-access conditions for the full call. Return `noalias` requires allocator-like disjointness. For local accesses, use proven disjoint byte extents and correctly scoped lifetimes, including inlining, repeated scope instances and exceptional edges. An RC count or a TS annotation is inadequate. | Native argument and return `llvm.noalias`. Access ops with the alias-analysis interface translate `alias_scopes` and `noalias_scopes`. The LLVM dialect exports the scope-declaration intrinsic when needed. [LangRef noalias](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L1510) · [LangRef scoped aliasing](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L7511) · [ModuleTranslation.cpp:2210–2269](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/lib/Target/LLVMIR/ModuleTranslation.cpp#L2210-L2269) |
| `!tbaa` | Derive access tags from physical shape and slot layouts through a canonical mapping of layout versions to compatible storage families. Distinct shape IDs alone cannot select disjoint alias types. Two shapes can use the same bytes, dictionary conversion can reuse storage, and runtime helpers can access an entire object. Tag only where all potentially aliasing accesses remain compatible, including across transitions and linked C bitcode. Leave mixed paths untagged or conservatively typed. | Native TBAA root/type/tag attributes and `tbaa` on supported ops. Export at most one tag per access. [LangRef TBAA](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L7328) · [ModuleTranslation.cpp:2247–2269](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/lib/Target/LLVMIR/ModuleTranslation.cpp#L2247-L2269) |
| `!range`, `!nonnull`, `!dereferenceable` | Integer `!range` describes native bits, using half-open ranges with LLVM width and wrap rules. A Number interval is insufficient for boxed bits or f64. Pointer metadata requires a decoded or independently valid native pointer. Nonnull has poison semantics on a null load. Dereferenceability additionally needs extent, provenance and a live allocation at the program point. Use definedness where required. JS non-nullishness alone supplies none of these pointer contracts. | `llvm.load dereferenceable` exports `!dereferenceable` or `!dereferenceable_or_null`. Callable boundaries support corresponding argument/return attrs, `llvm.nonnull`, `llvm.noundef` and `llvm.range` with a constant-range attribute where valid. Exact load `!range` and `!nonnull` lack stock fields/export. Use a hook when needed. Prefer the native result attribute to call/invoke `!range` when it expresses the required contract. [LangRef range](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L7608) · [LangRef load metadata](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L11798) · [LLVMOps.td:380–445](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/include/mlir/Dialect/LLVMIR/LLVMOps.td#L380-L445) · [Exporter tests](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/test/Target/LLVMIR/llvmir.mlir#L2490-L2524) |
| `llvm.assume` | Encode a proven boolean predicate on a dominated success path only. An assumption can refine an unboxed range or a native pointer when proof holds there. Keep an explicit test and compiled miss when the source can violate the candidate assumption. A checked dependency describes a point in execution. Do not encode it as a permanent property of memory. | `llvm.intr.assume` supports a condition and operand bundles. Use the condition form first. [LangRef assume](https://github.com/llvm/llvm-project/blob/f4215f9f611b/llvm/docs/LangRef.md#L28915) · [LLVMIntrinsicOps.td:640](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/include/mlir/Dialect/LLVMIR/LLVMIntrinsicOps.td#L640) |

For gaps, register a narrow C++ LLVM translation interface in the backend. Let namespaced attributes identify checked contracts on LLVM dialect ops and translate through `amendOperation` using the emitted instruction, or the function mapping for a function contract. Reject an attribute on an unexpected op or instruction kind. Apply before LLVM verification and optimization. Round-trip an explicit probe through the production exporter and inspect LLVM IR. This fits the existing in-process translation before runtime bitcode link. [MLIR LLVM translation extension](https://github.com/llvm/llvm-project/blob/f4215f9f611b/mlir/docs/TargetLLVMIR.md#L909-L938) · [Backend.cpp:398](../../crates/tsllvm-backend/cpp/Backend.cpp#L398) · [Backend.cpp:427](../../crates/tsllvm-backend/cpp/Backend.cpp#L427)

For example, an internal helper that reads one live i32 field through its pointer argument and returns it can carry `memory(argmem: read)`, `nofree`, `nosync` and `willreturn` once the native body proves each contract. The generic JS lookup may invoke an accessor and requires wider effects. A proven packed length loaded as i32 can carry a native range when the layout contract supplies both bounds. The boxed result and the mutable shape header use their own contracts.

Expose straightforward CFG and canonical pointers first. Fixed-layout, nonescaping allocations and cells let SROA and promotion remove storage. Sound access effects and alias metadata can let GVN forward or merge loads and LICM hoist loads when lifetime, address, and control safety also hold. A known native entry plus environment and call/construct/receiver proof permits a direct call and LTO inlining. A callable-object type alone gives only a callability fact. No contract applies to a path on which evaluating it could introduce a new trap, operation reordering, or undefined behavior.

## 4. Consumers beyond LLVM

**Decimal parsing.** The initial link view keeps the full UTF-16 decimal
parser when a directly observed parsing binding can receive dynamic input.
This is independent of generic coercion demand. The C runtime shares the
exact Clinger path across coercion and parsing operations, then uses the
compact libc converter where the link view has identified no parsing
binding. This preserves indirect calls and host values while keeping
whole-program string-content summaries out of the link decision.

The default `auto` policy aggregates requests from direct intrinsic calls
and observable realm bindings into the existing decimal link feature. A
realm lookup can summarize multiple uses. With `-v`, the compiler reports
each demand site visited in the closed-world scan and the final provider
decision. To exercise either provider with host bitcode, pass `-Xllvm
-tsllvm-decimal-parser=scalar` or `-Xllvm -tsllvm-decimal-parser=fast-float`.
The shared TableGen manifest supplies the mode names. Runtime conversion
still chooses the exact small-number path and the applicable slow path
according to the actual input span.

- **Ownership and RC.** Borrow immutable payloads while their owner remains live, coalesce reference traffic on proven paths, and omit it for immediate or persistent storage. Heap-backed immutable strings and objects can still die. Ordinary frozen objects retain normal ownership. For an admissible deep-frozen group, compute SCCs once after edges become stable, count external incoming refs at the SCC/group level, and maintain ownership on edges between groups. An arena with a single lifetime can use one count for the whole arena when the escape proof allows it. Conversion needs a publication and ownership protocol for existing aliases and roots. Weak references, finalizers and mutable outgoing edges need separate treatment before admission. This borrows the ISMM 2024 SCC technique. The Verona paper cited by the memory report treats immutable ownership as outside its scope. [Reference Counting Deeply Immutable Data Structures with Cycles, ISMM 2024](https://conf.researchr.org/details/ismm-2024/ismm-2024-papers/3/Reference-Counting-Deeply-Immutable-Data-Structures-with-Cycles-An-Intellectual-Abst) · [Verified memory report §B8](../../research/verified/12-memory-runtime-and-papers.md#b8-reference-capabilities-for-flexible-memory-management-veronareggio-oopsla-2023)
- **Tracing and barriers.** Scan with the same physical slot descriptors used by lowering. Immutable slots have no later writes to instrument. Initialization, publication, transition and reuse still follow the collector protocol. An old immutable slot can point to a young object. Preserve remembered-set and initial root obligations, and account for SATB old edges when a transition overwrites storage during marking. An acyclicity proof applies to actual outgoing representations, including internal slots, before it can skip trial-deletion candidates.
- **Workers and concurrency.** Share immutable native payload bytes under a verified publication and lifetime protocol. Give each destination the JS identities, prototypes, descriptors, ownership and mutable state required by Node's structured clone. A frozen sender record can yield a mutable receiver record. Zero-copy backing for an admissible data graph needs per-isolate wrappers or copy-on-write with observable clone identity, aliasing and cycles. Preserve rejection, getter evaluation, transfer/detach, supported shared memory and destination-realm rules. Begin with representation-independent immutable payloads such as string contents. [Node v26 worker message and clone semantics](https://github.com/nodejs/node/blob/v26.13.1/doc/api/worker_threads.md#considerations-when-cloning-objects-with-prototypes-classes-and-accessors)
- **Dispatch and caching.** Remove the IC or shape check when the access plan is already proved, such as on a private ordinary allocation with a dominating layout. Keep a shared watchpoint for mutable inherited or intrinsic resolutions, or eliminate it under semantic-link proof. Primitive string caches can key on immutable code units and explicit formatting inputs. Number caches need an operation-specific key that handles NaN and signed zero under the relevant equivalence, plus any radix or formatting mode. Locale and host configuration are explicit dependencies. Never key an effectful coercion or user-replaceable lookup solely by primitive payload.
- **Compile-time evaluation.** Fold reads of a known frozen config after proving intrinsic identity, successful initialization, data-only access, known values and no intervening effects that matter. Preserve object allocation identity when it can be observed, evaluation order, and completion behavior. The same approach can precompute console formatting on the supported primitive path and still perform the ordered write. For effect-free computations with inputs derived from mutable slots, use current-value proof or a guarded specialization.
- **TS and profile consumers.** Place a guard where it is both profitable and valid after evaluating the necessary operands, often a known callee entry or a loop preheader whose input values and dependencies remain valid. Bound versions and duplicate code. Reuse dominating guards. Across coercion, reentry or resume, check again when the effect summary permits invalidation. A mismatch uses the original operands in compiled JS semantics, with no extra exceptions. Wrong-hint builds deliberately exercise this contract.

## 5. Conformance and regression plan

Implement integrity operations through the shared descriptor and internal-method machinery. Resolve the actual callee, including when `Object.freeze` or a built-in property has been replaced. With the original Object intrinsics, `preventExtensions`, `seal` and `freeze` return a non-object input unchanged, and return the same object after success. `SetIntegrityLevel` first prevents extensions, then visits own keys in the specified order, including symbols and non-enumerable keys. Seal clears configurability. Freeze additionally clears writability on own data descriptors. Accessor functions remain callable, including setters, and the retrieved value may change. A nonextensible ordinary object accepts a request to set its prototype to the existing prototype and rejects a different prototype. Apply brand and exotic-specific behavior when present. A nonempty TypedArray can throw on freeze after becoming nonextensible. Preserve earlier mutations on failure, including updates already visible to reentrant code. [Object integrity APIs](https://tc39.es/ecma262/2026/multipage/fundamental-objects.html#sec-object.freeze) · [SetIntegrityLevel](https://tc39.es/ecma262/2026/multipage/abstract-operations.html#sec-setintegritylevel) · [OrdinarySetPrototypeOf](https://tc39.es/ecma262/2026/multipage/ordinary-and-exotic-objects-behaviours.html#sec-ordinarysetprototypeof)

`Object.defineProperty` evaluates the property key and descriptor in spec order, including descriptor getters and their abrupt completions. Validate the completed request against the current descriptor and extensibility. New omitted attributes default to false, while omitted fields on an existing descriptor preserve the relevant attributes subject to kind conversion. Compatible definitions on fixed descriptors succeed, including a SameValue write to a non-writable, nonconfigurable data property. Conflicting definitions throw from `Object.defineProperty`; `Reflect.defineProperty` returns false for rejected internal definitions and propagates abrupt completions. Assignment uses `[[Set]]` with the original receiver. When it returns false, strict assignment throws TypeError and sloppy assignment completes with its evaluated right-hand value. `Reflect.set` observes the boolean. An inherited non-writable property can block a write even to an extensible receiver. Accessors, primitive receivers, strict deletion, arrays and module namespace exports each follow their own internal methods. When supported, Proxy operations preserve trap order, receiver, errors, revocation and invariants, even for frozen targets. Give unsupported constructs their existing named compile diagnostics until the implementation lands. [ToPropertyDescriptor](https://tc39.es/ecma262/2026/multipage/ecmascript-data-types-and-values.html#sec-topropertydescriptor) · [Descriptor validation](https://tc39.es/ecma262/2026/multipage/ordinary-and-exotic-objects-behaviours.html#sec-validateandapplypropertydescriptor) · [OrdinarySetWithOwnDescriptor](https://tc39.es/ecma262/2026/multipage/ordinary-and-exotic-objects-behaviours.html#sec-ordinarysetwithowndescriptor) · [PutValue](https://tc39.es/ecma262/2026/multipage/ecmascript-data-types-and-values.html#sec-putvalue) · [Proxy internal methods](https://tc39.es/ecma262/2026/multipage/ordinary-and-exotic-objects-behaviours.html#sec-proxy-object-internal-methods-and-internal-slots)

Put Node differential fixtures in `tests/e2e` with the implementation PR that supports each case. Run `mise run difftest:all`, which includes `mise run difftest` and crosses both encodings with `-O0` and `-O2` and hints off/on/lie. Compare stdout byte for byte and check exit behavior. Opt into exact stderr comparison where the fixture requires it. Give each optimization an off-switch that selects the same generic compiled path. Extend deliberate bad hints or forced guard misses to each new speculation family. Add Test262 cases to the execution ratchet as support lands and use corpus cases for polyfills, live exports and console wrapping. [mise.toml:66](../../mise.toml#L66) · [scripts/difftest.ts:55](../../scripts/difftest.ts#L55)

| Differential cases | Structural FileCheck assertions |
|---|---|
| Reassigned `let`, rejected `const` assignment, TDZ on a captured const, loop iteration cells, cyclic imports and live writes. Mutable function properties and captures through a stable function binding. | Check promotion and capture copying on proven paths. Match cell reuse and checked loads where assignment, pre-init observation or aliasing is possible. |
| Strict/sloppy writes and deletes, sealed writable fields, nonextensible additions, compatible and incompatible descriptor changes with NaN and ±0, freeze before and after warming an IC, nested aliases, inherited properties and effectful frozen getters and setters. Test array length/holes and TypedArray errors with exotic support. | Match own-data plans, post-transition shape checks and the generic accessor path. Ensure a layout or value fact cannot flow through a widening write, dictionary change or failing integrity operation. |
| Replace `console.log` from an argument callback, wrap a saved original, mutate a prototype between two lookups, throw after mutation, and suspend between a guarded lookup and a later access. | Match lookup and guard position, native miss, abrupt/resume edges, and repeated dependency checks where required. Match absence of lookup guards only on the proved path. |
| Pass a wrong type with observable coercion, nullish values, negative zero, NaN, infinities, overflow boundaries, boxed and unboxed inputs, and polymorphic receivers. | Check proof-fed conversions and native miss paths in both encodings. Ensure `llvm.assume` and metadata appear only on the justified instruction or successor. |
| When group RC and shared backing land, retain through aliases across frame/call/worker boundaries, verify clone identity and mutation isolation, and check cyclic reclamation and lifetime accounting with native runtime assertions. | Check counts omitted for persistent data and group ownership on admissible edges. Ensure mutable state and nonpersistent roots retain required barriers and cleanup. |

In `tests/filecheck`, test each producer/consumer seam with positive and negative fixtures. Check the `dyn` plan and `--emit=mlir-llvm`, then inspect emitted LLVM IR with the production `--emit=llvm-ir` path at `-O0` where possible. This path still links runtime bitcode, so scope metadata checks to the specific generated function or access. Add `-O2` checks for selected eliminated loads, spills or indirect calls without relying on incidental optimized text. Include a malformed attribute test for each custom exporter contract and leave LLVM's verifier enabled. [Console LLVM IR test precedent](../../tests/filecheck/Conversion/console.mlir#L1)

The annotated arithmetic benchmark measures the existing one-clone Number
entry. It builds the erased source, the annotated source with AST hints,
and the annotated source with deliberate Number predictions. Each binary
runs the same recurrence first with a Number offset and then with a
numerically equivalent String offset. The String reaches the native
entry's tag test and takes the compiled boxed continuation. The report
records wall time, p95, compile time and executable size for both boxed
encodings. The two Node runs and every native run must agree on the
checksum. These measurements cover bounded expression bodies with
observable results, so they inform clone costs before extending
specialization across effects or loop boundaries.

Every hint family (scalar, property slot, element kind, enum category)
registers a lie generator in `crates/tsllvm-frontend/src/hints.rs`. A unit
test fails for a family without one. `TSLLVM_HINTS=lie` applies all of
them, and `TSLLVM_HINTS=lie:<family>` applies one, so a regression points at
its family. A new family, such as receiver class, discriminant set or
comment annotations, lands with its lie generator.

The bench job gates typed builds against their erased JavaScript
(principle 6). `bench/typed/` holds annotated copies of `class-layout`,
Octane Richards and DeltaBlue. `mise run bench:typed-check` strips each copy
with Node's `module.stripTypeScriptTypes` and requires the result to equal the
pinned JavaScript after whitespace normalization, so the erased build compiles
the same source as the JavaScript benchmark. For these copies and
`annotated-arithmetic`, the erased, annotated and lying-hint builds run in
30 alternating rounds on one runner (erased, annotated, lying; then reversed),
and each timing check takes the median per-round ratio against erased with a
bootstrap 95% interval (`scripts/bench-gate.ts`). The job fails in either
encoding in four cases. The whole annotated interval lies more than 2% above
erased. The whole lying-hint interval, or the annotated one under forced
misses, lies more than 6% above. The annotated executable is more than 1%
larger. A build prints other output than Node. A build byte-identical to
erased is not timed. Timing failures fail the job on pull requests labelled
`ci:bench` and are reported elsewhere, including on pushes to main. A measured
cost beyond a bound that has an open issue is listed in `trackedCosts` in
`scripts/bench.ts` with its own bound; today that is annotated NaN-box Octane
Richards at 5%. The bounds and the first measurements
are in [research/measurements.md](../../research/measurements.md#typescript-gate-and-guard-miss-counter).

The MLIR pass qualification benchmark uses one pipeline baseline with
the current local promotion and compares one change at a time. It removes
`mem2reg`, adds `sroa` ahead of promotion, adds either `inline` or `sccp`
before CSE, and enables checked multiplication. The standard Func inliner
extension lets the experiment inline native arithmetic bodies. Dynamic
operations still need their own legality interfaces before they can
participate in inlining. The benchmark records LLVM dialect size, stack
allocations, direct calls, checked products, compile time, and executable
size for each encoding. Every configuration must match Node's checksum.

## 6. Prior art and the mechanism to carry over

| Evidence | Application |
|---|---|
| V8 `LookupIterator::PrepareForDataProperty` generalizes field constness and representation as objects change. Map descriptor tracking distinguishes this optimization state from JS property attributes. [V8 lookup.cc:431](https://chromium.googlesource.com/v8/v8/%2B/94b3d99e996d3297b49147e37b901dfd1b291c3b/src/objects/lookup.cc#431) · [V8 fields and elements](https://github.com/v8/v8/blob/main/docs/objects/fields-and-elements.md) | Keep descriptor permissions, representation and never-written proof independent. Invalidate across incompatible stores or shape transitions. |
| JSC's DFG looks up property replacement watchpoints and subscribes to structure transitions. SpiderMonkey CacheIR explicitly guards receiver and prototype shapes for suitable accesses. [JSC DFGGraph.cpp:1324](https://github.com/WebKit/WebKit/blob/main/Source/JavaScriptCore/dfg/DFGGraph.cpp#L1324) · [JSC DFGGraph.cpp:1809](https://github.com/WebKit/WebKit/blob/main/Source/JavaScriptCore/dfg/DFGGraph.cpp#L1809) · [SpiderMonkey CacheIR.cpp:797](https://github.com/mozilla-firefox/firefox/blob/main/js/src/jit/CacheIR.cpp#L797) | Use shared predicates for replacement, layout and prototype dependencies. Resolve the miss in compiled generic code. |
| Hermes has a scalar type-inference pass for IR. Its Static Hermes typed language can insert throwing checked casts. GraalJS uses Truffle Shapes, whose property assumptions can cover a present storage location or a negative lookup. [Hermes inference](https://github.com/facebook/hermes/blob/static_h/lib/Optimizer/Scalar/TypeInference.cpp) · [Hermes typed language](https://github.com/facebook/hermes/blob/static_h/doc/TypedLanguage.md#runtime-typechecking) · [GraalJS JSObject](https://github.com/oracle/graaljs/blob/master/graal-js/src/com.oracle.truffle.js/src/com/oracle/truffle/js/runtime/objects/JSObject.java) · [Truffle Shape](https://www.graalvm.org/truffle/javadoc/com/oracle/truffle/api/object/Shape.html#getPropertyAssumption(java.lang.Object)) | Use native inference to earn representation facts. Keep TS predictions advisory. Reuse lookup assumptions across objects, intrinsics and module access where each predicate's semantics allow it. |
| Swift checks exclusive access to storage and lets multiple references name an instance. Rust distinguishes shared access with interior mutability via `UnsafeCell` and exclusive mutable access. [Swift exclusivity](https://www.swift.org/blog/swift-5-exclusivity/) · [Swift classes](https://docs.swift.org/swift-book/LanguageGuide/ClassesAndStructures.html) · [Rust Reference aliasing rules](https://doc.rust-lang.org/reference/behavior-considered-undefined.html#r-undefined.alias) | Prove scoped exclusivity or borrowing independently of rebinding and referent immutability. Derive these facts from JS execution and lifetime. |
| Verona isolates mutable regions through capabilities. Pony distinguishes sendable unique `iso` and immutable `val` from a locally read-only view. The ISMM paper uses stable SCCs to count deeply immutable graphs with cycles. [Verona paper](https://arxiv.org/abs/2309.02983) · [Pony capability guarantees](https://tutorial.ponylang.org/capabilities/guarantees.html) · [ISMM 2024 preprint](https://www.microsoft.com/en-us/research/uploads/prod/2024/05/preprint.pdf) | Start with per-isolate ownership and explicit publication. Admit deeply immutable storage to shared lifetime handling only after proving graph closure and preserving Node's worker semantics. |

## 7. Consolidation PR sequence

| PR | Implementation and expected win |
|---|---|
| 1. Slot and SSA facts | Add the shared query and transfer interface around existing local/cell promotion, initialization, literal types and bounded range. Migrate the capture-copy and hinted-subtraction clients in separate small changes if needed. Check fewer lexical loads, tags and box/unbox pairs in loops and closures. |
| 2. Ordinary descriptor semantics | Add shared define/integrity mutation paths and Node fixtures before using the new postconditions. Route shape transitions and IC misses through the same descriptor semantics. Use stable own-data projections where proved. Measure repeated reads of sealed or frozen records and mutation-heavy controls. |
| 3. Dependencies and summaries | Feed existing direct calls, module cells and the intrinsic registry through the shared effect/escape summary and predicate interface as those migrations land. Check direct callee selection and guard removal on closed inputs, with wrap/replace and prototype-mutation controls. |
| 4. Late native contracts | Add native LLVM attributes from proven fixed slots and leaf calls. Land each exporter hook only with a producer, negative tests and a measurable consumer. Start with constant payloads and native attributes, then scope alias/range metadata and TBAA to verified byte layouts. Measure GVN/LICM/SROA outcomes alongside executable time and size. |
| 5. Lifetime optimizations | Teach ownership insertion and frame splitting about bounded borrows, persistent payloads and known escape. Measure allocation and RC reduction on private closures, strings and frames, and verify exceptional/resume cleanup. Add graph-group RC, then worker backing sharing as independently gated follow-ups once the collector and worker contracts support them. |

Use `mise run bench` on baseline and candidate revisions with identical compiler settings, host, Node and sample count. Keep Node output verification enabled for every case. Use both encodings and hints on/off as reported by the runner. Start with `hinted-subtraction.js`, `mixed-arithmetic.js` and `string-concat.js`, then add checksummed workloads for closures, shape transitions, frozen configs, built-in replacement and, when supported, worker payloads. Record elapsed time, compile time and executable size from `out/bench.json`; pair timings with IR checks or allocation, guard-miss and RC counters where available. Track the cost of shape transitions, failure paths, versioning and analysis on representative corpus programs. The wins above are hypotheses. Keep optional metadata and specialization behind their measurements. [Benchmark runner](../../scripts/bench.ts#L23) · [Build and benchmark tasks](../building.md#value-encodings-and-benchmarks)
