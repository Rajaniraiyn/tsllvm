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
transfer. The compiler renders the graph as MLIR for both literal matchers
and the current ORC backend. A standalone backend can consume the same
graph directly.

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

`mise run regexp:unicode` regenerates tables from pinned Unicode 17.0.0 data
and ECMAScript alias lists. The script checks each archive or text input before
using it. Normal builds consume checked-in tables and can run offline.
Set algebra and case-equivalence closure run in the compiler. The runtime
case table supports case-insensitive backreferences and word boundaries.
Offsets and captures use UTF-16 code units. In Unicode modes input reads
combine valid surrogate pairs in either direction.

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
character-set compiler, and matcher CFG as constant constructors. LLVM ORC
LLJIT lowers that CFG to a callable native entry. It resolves only the
explicit matcher helper ABI and holds the generated code for the lifetime
of the executable. It never resolves runtime helpers by searching exported
program symbols.

The process caches immutable matcher entries and capture metadata by source
and flags. Each construction still gets its own RegExp object and lastIndex.
Cloning a RegExp can share the matcher whenever the changed flags affect
only the wrapper. The Rust compiler returns syntax errors to the synchronous
runtime exception boundary before publishing an object.

Unbounded direct constructor sites take an address of the optional
compiler entry. The ELF driver supplies the compiler with as-needed
linking so discarded sites leave no shared library dependency. Calls
through aliases, computed keys or String protocol fallback use the same
runtime compiler entry and can resolve it on the first pattern that
needs compilation. The loader holds the compiler for the lifetime of
its generated matchers. Both paths initialize ORC on their first cache miss.

Static linking and foreign executables require a target-native compiler
deployment strategy. Legacy RegExp statics and syntax-level iterator
consumers remain outside this work.

## Regular subsets and string classes

When a pattern has no captures or lookarounds and every quantified atom is
known to consume input, the compiler can use a prioritized walk of its NFA.
It memoizes branching states by input offset over the entire search. The first
visit to a state has the highest priority, and a failed visit rules out that
state for every later start. This subset supports optional, star and plus
quantifiers. Other repetitions use the general state registers.
Unicode properties of strings and `\\q` sets compile to a trie in the matching
direction. A terminal branch tries longer members first and can backtrack to
the shorter terminal before trying a single-character or empty member.
