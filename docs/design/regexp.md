# Native RegExp matching

The front end reads oxc's validated pattern tree and emits a native matcher
function per literal or constant constructor site. The generated CFG contains
the alternatives, repetition bounds, capture stores and assertion direction.
A failed path restores the offset and registers from its choice frame and
branches to the saved continuation. Character classes are constant sorted
intervals compiled from the pattern. The matcher never parses the source or
fetches instructions from a pattern at runtime.

The Rust `tsllvm-regexp` crate owns parsing, character-set construction
and the typed matcher graph. A matcher block contains local helper results,
unsigned comparisons and counter operations, followed by a native control
transfer. The AOT compiler renders the graph as MLIR. Dynamic compilation lowers
the same graph directly to native code.

The continuation order, Unicode domains and capture initialization follow
[ECMA-262 RegExp pattern semantics](https://tc39.es/ecma262/multipage/text-processing.html#sec-pattern-semantics).
Optional zero-width iterations backtrack when they make no progress.
Lookarounds restore the starting position and discard internal alternatives.
A successful positive lookaround keeps the chosen capture registers. The
runtime shares the ordinary property layout, prototype lookup, native
functions and array allocation. RegExp methods are actual properties, so
replacing an instance's `exec` affects `test`, and saved methods keep their
original identity.

## Prior art

- Irregexp separates generated matching control flow from the explicit
  backtracking stack and has a position-only fast path for simple greedy
  repeats. Full state snapshots are an initial implementation here. The set
  of live registers at each continuation can later reduce those snapshots.
  [V8 regexp-compiler.cc:128–243](https://github.com/v8/v8/blob/6dedd772af366e3bfd6d614b7838b525e4c87720/src/regexp/regexp-compiler.cc#L128-L243)
- RE2's ordered NFA tracks submatch offsets and preserves prioritized choices
  with bounded matching complexity. A regular subset can use that approach
  after distinguishing patterns that read captures or make atomic assertions.
  [RE2 nfa.cc:8–26](https://github.com/google/re2/blob/2da0056814cf180480a19f5cf811e7e1c054bf6d/re2/nfa.cc#L8-L26)
- Hyperscan builds literal search acceleration separately from match handling.
  A search-start filter for a proven mandatory literal can accelerate the
  outer search without changing continuation order.
  [Hyperscan rose_build_lit_accel.cpp:375–464](https://github.com/intel/hyperscan/blob/017268f8455fd6095b7045fd85f2efd26a3c5604/src/rose/rose_build_lit_accel.cpp#L375-L464)
- PCRE2 JIT emits separate matching and backtracking code paths. Its stack
  handles fallback within generated code. The representation here follows
  ECMAScript's capture and assertion rules.
  [PCRE2 pcre2_jit_compile.c:109–174](https://github.com/PCRE2Project/pcre2/blob/2e7e48c2e3c5fdb219f29632053a11c6aaa86a78/src/pcre2_jit_compile.c#L109-L174)

## Unicode and scope

`mise run generate` regenerates tables from pinned Unicode 17.0.0 data
and ECMAScript alias lists. The script checks each archive or text input before
using it. Normal builds consume checked-in tables and can run offline.
Set algebra and case-equivalence closure run in the compiler. The runtime
case table supports case-insensitive backreferences and word boundaries.
Offsets and captures use UTF-16 code units. In Unicode modes input reads
combine valid surrogate pairs in either direction.
The shared matcher helper uses a bounded UTF-16 unit load for a single
interval in forward code-unit mode. Other matcher modes and multi-interval
sets use the same helper entry and its general range search.
A non-multiline start assertion at the native entry proves that no later
candidate can match. Both emitters mark the same assertion in the shared CFG.
The runtime stops after the first failed attempt while still applying the
ordinary `lastIndex` rules. Multiline and choices before the assertion use
the general search.

Every compiled pattern also carries the set of code units that can start a
match, when its first read can be bounded: a bitmap of units below 256 and one
bit for all higher units. The set is computed from the pattern tree with the
same character sets and case closure as the matcher. Assertions and
lookarounds read nothing at the start and only widen the set. A pattern that
can match the empty string, or that starts with a backreference, has no set.
The search runs the matcher only at starts whose unit is in the set. Outside
Unicode modes it scans past other units directly; in Unicode modes it still
advances by code points and tests the lead unit. Results and `lastIndex` are
unchanged because a skipped start could not have matched. Literal and
constant-constructor patterns get the set at build time; runtime-built
patterns get it from the same analysis when they are compiled.

RegExp, its prototype methods and accessors, and the String entry points
share the intrinsic registry. The constructor snapshots the realm binding
before argument evaluation and uses a compiled matcher on a pristine binding.
On a watchpoint miss, it invokes or constructs the observed replacement.
String methods resolve well-known symbols through ordinary property lookup.
Getters and overrides therefore run before fallback string coercion.

Match and replace advance empty global matches in UTF-16 code units or
Unicode code points as specified. Search saves and restores the exact
`lastIndex` value. Global match and search use the native match text or
offset directly after resolving the built-in exec method. MatchAll and split use species construction. The default
species shares the existing native matcher when only wrapper flags change.
MatchAll returns a lazy iterator with independent matching state. Array.from
consumes it through the same iterator protocol it uses for user objects.
[ECMA-262 RegExp prototype methods](https://tc39.es/ecma262/multipage/text-processing.html#sec-properties-of-the-regexp-prototype-object)

## Runtime compilation

Native compilation also supplies new matchers for the String protocol fallback tracked in
[#143](https://github.com/Rajaniraiyn/tsllvm/issues/143).

An unbounded direct constructor invokes the ordinary RegExp initialization
path with a native compiler entry. It performs IsRegExp, source and flags
lookup, coercion and flag validation in the runtime. The compiler receives
UTF-16 code units and the validated flag bits. It uses the same oxc parser,
character-set compiler and matcher CFG as constant constructors. The
target-native emitter resolves calls from the existing matcher helper
table and keeps the generated code for the process lifetime.

The cache stores immutable matcher entries and capture metadata by source
and flags. Each construction still gets its own RegExp object and lastIndex.
Cloning a RegExp can share the matcher whenever the changed flags affect
only the wrapper. The Rust compiler returns syntax errors to the synchronous
runtime exception boundary before publishing an object. Constant and runtime
patterns share conversion to Node's diagnostic messages. When the reason
depends on the rejected token, use the parser's offset into the quoted
UTF-16 input so a later invalid token cannot change the first error.

Direct constructors, aliases, computed keys and String protocol fallbacks
use the same linked compiler entry. The driver supplies a target-matched
static archive containing the frontend and native emitter. After MLIR
canonicalization, the reachability pass checks the observable realm roots
and property paths. A closed program with only literal matchers and ordinary property paths
can drop runtime compilation, including reads of named captures.
Unknown property keys, exposed constructors, String protocols and open
calls retain it. In the precompiled runtime build a weak entry allows the
same program analysis to control archive extraction. In bitcode mode the
analysis folds the shared runtime link capability before LLVM dead-code
elimination. The driver adds the archive only when optimized LLVM still
references its entry. This keeps unrelated compiler-builtins from pulling
Rust support code into other executables. Cross linking uses the target's
libc and archive. Legacy RegExp statics and
syntax-level iterator consumers remain outside this work.

## Standalone backends

The shipped runtime compiler uses the shared pattern frontend with
target-native emitters for x86-64 and AArch64 Linux. The emitters spill block-local results into fixed stack slots and
emit branches and calls to the existing matcher helpers. Switches use
balanced comparison trees, including the backtracking continuation switch.
Ranges live with the machine code. Linux x86-64 and AArch64 use their native
C ABI. The executable maps each finished image writable during emission,
flushes its instruction cache, then changes it to read/execute before
publishing an entry. Layout and emission use the same instruction forms,
with bounds for the image size and stack slots. The cached matchers retain
the image for process lifetime, as ORC did. Pointers for helper calls come
from the linked runtime, and pattern input can only supply typed operands.

| Option | Footprint, latency and throughput | Deployment and security |
| --- | --- | --- |
| Direct native emitter | The x86-64 emitter object has 2,940 bytes of text and read-only data. The stripped probe below measured 1,058,240 bytes with the parser and runtime, 107 µs first compile, 17.8 µs per warm cache miss and 281 ns per input. | Linux x86-64 and AArch64. Small ISA and C ABI surface with writable-to-executable publication. Mach-O hardened JIT permission support needs a platform adapter. |
| Historical MLIR + LLVM ORC | The prior CI artifact contains 6,355,848 bytes of `libtsllvm.so`, 117,379,672 bytes of MLIR and 153,493,256 bytes of LLVM shared libraries. The same probe measured 33.9 ms first compile, 9.86 ms per warm cache miss and 574 ns per input. | Used Linux host dynamic linking. The matcher helper allowlist limits symbol resolution; runtime deployment includes the toolchain libraries and loader. |
| LLVM ORC linked statically with the native target and no MLIR | The stripped native-target `LLJIT` probe measured 31,185,856 bytes, 6.78 ms first compile, 4.21 ms per warm cache miss and 223 ns per input. Its executable was 30,127,616 bytes larger than the direct probe. It uses the same matcher graph, parser, helper ABI and system libc. | Can target additional LLVM-supported platforms, subject to static libc, LLVM dependency packaging and executable-memory APIs. Keeps LLVM code generation and JIT linking in each reachable program. |
| Copy-and-patch native stencils | A precompiled stencil could replace an encoder operation with a byte copy and targeted relocation. No size or timing measurement is available. The current encodings are already fixed forms with immediates and branch fixups. | Requires pinned native templates and relocation verification for each OS and ABI. Uses the same executable-memory policy. |
| Cranelift | An independent optimizing backend would require lowering and register allocation for this graph. No size or timing measurement is available. | Covers additional target configurations, with platform-specific code publication. A Rust code generator would add a second runtime implementation language to the emitter. [Cranelift codegen](https://docs.rs/cranelift-codegen/latest/cranelift_codegen/) |

The paired direct and LLVM-only measurements use the same Ubuntu 24.04
x86-64 runner, native LLVM target and stripped executables. The LLVM probe
links LLVM from static archives and uses the runner’s system libraries.
Both compile 101 versions of a pattern containing a named capture,
alternatives, counted repetition and lookahead. After the first compile
they average 100 uncached patterns. They then alternate a passing and
failing input for one million calls and each reports 500,000 matches.
The comparison covers one workload. LLVM matched about 26% faster in
this run, while the direct emitter compiled warm cache misses about
236 times as fast. [CI measurement](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46468561275/job/142024685130)

The historical shared-ORC numbers come from a separate x86-64 Linux host
with Clang 23.1.3 and the same workload. A separate fully static native
probe on that host had no ELF dynamic section and matched 500,000 inputs,
with 136 µs first compile, 39 µs per warm cache miss and 594 ns per input.

Run `mise run bench:regexp:emitters` with the LLVM development archives
to reproduce the paired comparison.

Reproduce the native probe on a Linux host with these commands. Pass the path
to an existing ORC-era `libtsllvm.so` as the argument to compare ORC, with its
matching LLVM/MLIR directory on the library search path.

```sh
cargo rustc --release -p tsllvm-regexp --features native --crate-type staticlib
clang -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -Iruntime \
  bench/regexp-emitter.c \
  target/release/libtsllvm_regexp.a -lm -ldl -lpthread -o /tmp/regexp-emitter
/tmp/regexp-emitter
```

## Regular subsets and string classes

When a pattern has no captures or lookarounds and every quantified atom is
known to consume input, the compiler can use a prioritized walk of its NFA.
It memoizes branching states by input offset over the entire search. The first
visit to a state has the highest priority, and a failed visit rules out that
state for every later start. This subset supports optional, star and plus
quantifiers. Other repetitions use the general state registers.
Memoized choice frames save the input offset and continuation. General frames
save the full register state. Small memo tables use zero-initialized storage
in the matcher invocation. Larger tables allocate on their first visit.
Every candidate start shares the same table for that execution.
Unicode properties of strings and `\\q` sets compile to a trie in the matching
direction. A terminal branch tries longer members first and can backtrack to
the shorter terminal before trying a single-character or empty member.
