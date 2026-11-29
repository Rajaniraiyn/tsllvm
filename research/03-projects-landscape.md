> **Superseded in part.** This file was compiled from web search and documentation. Where it conflicts with `research/verified/`, which was checked against code, commits, PR diffs and the full text of papers, the verified file wins. See "Corrections" in each verified report.

# 03 — Projects Landscape: AOT / Novel-JIT Compilers for Dynamic & Gradually-Typed Languages (2020 – Nov 2026)

Research date: 2026-11-29. Scope: open-source and industrial projects that compile JS/TS, Python, Lua, Ruby (plus reference designs from other languages) ahead of time, or with JITs that are not classic bytecode-interpreter-plus-tiers.

Conventions:
- Every non-trivial claim has a source URL inline. **UNVERIFIED** marks things I could not confirm from a primary source during this pass (often from memory or a secondary source only).
- "Self-reported" means the number comes from the project's own README/blog and was not independently reproduced.
- Status dates are taken from release pages / announcements as fetched on 2026-11-29.

---

## 0. TL;DR for tsllvm

1. **2026 is the year "TS → native without a JS engine" went mainstream-experimental.** Three serious efforts appeared/matured: **Vercel Labs `scriptc`** (TS checker → typed IR → LLVM, refcount + cycle collector), **Perry** (Rust, SWC → LLVM, NaN-boxing, generational GC), and **Bun AOT** (`bun compile`, whole-program type inference into JSC's object model, no JITs in the binary). All three **freeze or restrict built-in prototype mutation**, all three **compile constant `eval`/`new Function` strings at build time**, and all three need *some* runtime story for non-constant code strings — scriptc rejects or uses a slow "dynamic tier", Perry and Bun use **an in-process interpreter** (Perry: "linked interpreter"; Bun: JSC's LLInt). tsllvm's "no interpreter fallback" rule is stricter than every shipping competitor.
2. **Every project that tried to be faithful to full language semantics kept an interpreter or a VM** (Hermes/shermes, Bun AOT, Perry, PyPy, GraalPy/TruffleRuby, YJIT/ZJIT, Sorbet compiler, Cinder, mypyc, Nuitka). Every project that went interpreter-free **dropped features** (Porffor: no eval; Codon/LPython/SPy/Mojo/Spinel/Crystal: language subsets). There is no existence proof yet of an interpreter-free, spec-faithful compiler for JS/Python/Ruby. tsllvm's JIT-at-IR-level plan is the only way to square that circle and should be treated as the core research risk.
3. **CPython's copy-and-patch JIT is being removed** after PEP 836 was withdrawn on 2026-10-19 (https://lwn.net/Articles/1102102/). Do not use it as a model of success; use it as a model of "a 5–10% JIT inside a reference-counted, C-API-bound VM is hard to justify".
4. **Memory management convergence**: AOT-for-dynamic-languages projects that avoid tracing GC almost all use **RC + cycle collector** (scriptc, CPython, Nim ORC) or **Perceus-style compile-time RC** (Koka, Lean 4, Roc). Projects that care about throughput on object-heavy code use a **generational tracing GC** (Perry, ts-aot, Bun/JSC, Julia, Codon's Boehm). This is directly relevant to tsllvm's "minimise tracing GC" goal.

---

## 1. JavaScript / TypeScript

### 1.1 Vercel Labs `scriptc` — this is what "TypeScript-C by Vercel Labs" is
- **What**: Experimental Apache-2.0 TypeScript/JavaScript → native executable / WASI compiler. Repo created 22 July 2026; ~4.9k stars by late Sept 2026. https://github.com/vercel-labs/scriptc, https://www.infoq.com/news/2026/09/vercel-scriptc-node/
- **Why the "TypeScript → C" name**: early versions (≤0.1.x) emitted readable C as a primary backend. **v0.2.0 (30 Sep 2026) removed the C backend, the debug C backend and "automatic C fallback"; LLVM is now the only codegen backend** (`--emit=c` no longer accepted). https://github.com/vercel-labs/scriptc/releases/tag/v0.2.0. Current docs: "`--backend` accepts only `llvm`"; a C compiler is only needed for `--sanitize` builds and for the precompiled C runtime pack. https://scriptc.dev/llms.txt
- **Architecture**: Uses the real TypeScript checker for parsing/type-checking (originally the JS `typescript` package on Node 24+; v0.2.0 bundles a "self-hosted native TypeScript parser and checker", an LLVM helper, a precompiled C runtime pack and a **compile-time evaluator**). Lowers to a typed IR → LLVM IR → native, or WASI Preview 1. https://github.com/vercel-labs/scriptc/releases/tag/v0.2.0
- **Tiers**: Static (default, AOT from types); "dynamic" for `any`/untyped code; "rejected" constructs produce a build-time diagnostic (`SCxxxx`) with a rewrite hint. In ≤0.1.x the dynamic tier was an **embedded quickjs-ng (~620 KB)** (https://www.infoq.com/news/2026/09/vercel-scriptc-node/); current docs describe the dynamic tier as **native functions that check types and look up properties at runtime** and offer `--tier=static-only` to make every dynamic construct an error. QuickJS is not mentioned in v0.2.0 notes ("Effect flow compiles without an embedded JavaScript engine"). https://scriptc.dev/llms.txt — whether QuickJS is fully gone: **UNVERIFIED**.
- **Value representation**: numbers treated as doubles by default with integer inference deferred (criticised by Filip Pizlo, per InfoQ); opt-in `Int32` contract types; strings stored as **UTF-8** (a spec deviation from UTF-16). https://www.infoq.com/news/2026/09/vercel-scriptc-node/, https://scriptc.dev/llms.txt
- **Memory management**: **Reference counting + cycle collector**; `Acyclic` classes skip cycle-collector headers; `ProgramLifetime` objects are immortal. Inline retain/release in release builds. https://scriptc.dev/llms.txt
- **Node API**: subset compiled to a native runtime (e.g. `node:http.createServer`); npm packages partial; `--npm-static=<pkg>` compiles named packages statically. https://github.com/vercel-labs/scriptc/blob/main/README.md
- **Known deviations**: UTF-8 strings; `Object.keys` reports declaration order; `process.argv[0] === "scriptc"`. Differential tests compare stdout/stderr/exit code byte-for-byte against Node. https://www.infoq.com/news/2026/09/vercel-scriptc-node/
- **Performance (third-party, v0.0.16)**: startup 1.78 ms vs Bun 21 ms vs Node 62 ms; ~1.9 MiB idle RSS for an `http` server; but Hono needed the dynamic tier and got 18.4k req/s vs Bun 70.5k; a byte-array workload ran ~7.5× **slower** than Node 24; compiling the TS compiler itself hit an ICE. https://www.infoq.com/news/2026/09/vercel-scriptc-node/
- **Conformance**: no test262 number published (**UNVERIFIED**/none found).
- **Relevance**: closest in spirit to tsllvm (types from the real checker, LLVM, RC not tracing GC). Its weak points — slow untyped code, no integer inference, UTF-8 strings, rejected constructs — are exactly where tsllvm must do better.

### 1.2 Perry (PerryTS)
- **What**: Rust-written "native TypeScript/JavaScript compiler", SWC → LLVM, targets macOS/Linux/Windows/iOS/Android/watchOS/tvOS plus JS/Wasm web output; also a UI toolkit across 11 targets. 5.1k stars, **17,467 commits** on main (strongly suggests heavy AI-assisted development). https://github.com/PerryTS/perry
- **History**: launch post dated 15 Jan 2025 said codegen used **Cranelift**; current README says **LLVM**. Project notes mention the backend cutover caused regressions "due to NaN-boxing overhead in the new backend". https://www.perryts.com/en/blog/introducing-perry/, https://github.com/PerryTS/perry/blob/main/README.md, https://braindetox.kr/en/posts/perry_typescript_llvm_compiler_2026.html (secondary)
- **Value repr / memory**: **NaN-boxing** (shared runtime `libperry_runtime.a` with the self-hosting "Anvil" compiler, https://github.com/perryts/anvil); "escape analysis, scalar replacement, and a **generational GC**". Hello world ≈34 KB; typical runtime-linked binary ≈5.5 MB. https://github.com/PerryTS/perry
- **Type use**: Types are **erased** at runtime (a `string` parameter accepts a number); monomorphization of generics and static dispatch where types allow. https://raw.githubusercontent.com/PerryTS/perry/main/docs/src/language/limitations.md
- **Dynamic features** (from the limitations doc above):
  - Constant `eval`/`Function` bodies compiled AOT; **runtime-generated bodies go to a "linked interpreter" without full engine parity** (so Perry *does* have an interpreter fallback). Optional V8 embedding mode for npm packages without native implementations (launch post).
  - `import()`/`require()` only resolve modules in the compiled graph.
  - `obj.__proto__ = x` stores a literal property (spec violation); `Object.setPrototypeOf` works.
  - **Built-in prototypes are read-only**: replacing/deleting existing members of `Array.prototype`, `Object.prototype` etc. throws `TypeError`; adding new members allowed (except on `Object.prototype`, `Function.prototype`, iterator prototypes).
  - Proxy: "partial"; Reflect metadata only via decorators; WeakRef/FinalizationRegistry supported; Wasm only via optional wasmi host.
- **Conformance**: self-reported ~97% (2792/2863) of Node's own test suite across 53 `node:*` modules; ~50 npm packages (Express, Fastify, pg, ws…). No test262 number found. https://github.com/PerryTS/perry/blob/main/README.md
- **Performance (self-reported, M1 Max)**: wins on numeric kernels (fib 309 ms vs Node 987 ms), loses on JSON pipeline (1649 ms vs Node 1010 ms / Bun 647 ms), method_calls, binary_trees. Peak memory 3.5 MB vs Node 36 MB. Same README.

### 1.3 Bun AOT (`bun compile`) — what "Bun's upcoming AOT" is
- **What**: Experimental whole-program AOT compiler inside Bun. `bun compile` compiles a TS/JS program **including npm packages** to machine code and appends it to a copy of the Bun runtime; **the JSC JITs are not in the binary**. Docs page dated Nov 2026. https://bun.com/bun-aot-how, https://bun.com/docs/compiler/aot.md
- **Status**: In canary as `bun build --compile --aot [--trim]` (Bun 1.4.4 canary, Oct 2026; absent from stable 1.4.4) https://ai.satyajit.si/articles/bun-aot ; Jarred Sumner: "Merging Bun AOT next week, then testing on Claude Code. Expecting 2–3× less memory + CPU" https://x.com/jarredsumner/status/2113633043483443463 (claim, not a benchmark). Stable release version: **UNVERIFIED**.
- **Architecture** (https://bun.com/bun-aot-how):
  - Runtime is still **JavaScriptCore**: same JSValue encoding, Structures, GC, arrays, strings, **interpreter (LLInt)**.
  - Front end parses, type-checks, lowers to SSA; a whole-program **Link** pass runs a fixpoint over per-function summaries; one optimizer "Walk" + backward DCE; own `machine/` backend (isel, block order, regalloc, encoding for x64/arm64). **Not B3/Air** for JS (B3/OMG still used for Wasm).
  - **TS types never remove a check** — they only choose what to speculate on. Proof comes from definitions, dominating checks, Link, or direct callers. `int32` from `"bun"` is a checked contract type.
  - **No OSR exit, no deopt to interpreter for compiled code.** Failed checks go to a generic "diamond" arm, a loop version that restarts the iteration if nothing observable happened, or a `SlowBody` function version with no speculation. Wrong-typed field stores move the property to extra-property storage.
  - Compiled objects have no butterfly; Cell32 references (32 GB/thread cap unless `--aot-huge-heap`). Stack maps only at suspension points.
- **Dynamic features**: `eval`, `new Function`, `node:vm` **work, interpreted by LLInt** (no JIT → slow); strings the build can constant-evaluate are compiled and used when the runtime string matches; non-analysable calls may throw `EvalError`; `--disallow-code-generation-from-strings` available. Any of eval/`vm`/computed `import()`/native addons/FFI/inspector widen escaping objects' field types to "anything". Built-ins are frozen: replacing/redefining/deleting built-in members throws `TypeError`; adding works except on `Object.prototype`. Module resolution fixed at build time (`require.cache` edits ignored). Runtime-loaded Wasm is interpreted. No breakpoints. https://bun.com/docs/compiler/compatibility.md
- **Measured (third party, canary)**: hello world 140 MB → 25.6 MB with `--aot --trim`; Hono app startup 36 ms → 15 ms; fib(35) 62 ms → 44 ms; peak RSS roughly unchanged. https://ai.satyajit.si/articles/bun-aot
- **Relevance**: the most sophisticated design for "AOT JS with speculation but no deopt". It is the best available blueprint for tsllvm's AOT tier. The key difference is that Bun keeps LLInt for code strings, and tsllvm forbids that.

### 1.4 Hermes / Static Hermes (`shermes`)
- **What**: Meta's JS engine. "Static Hermes" was the code name for the `static_h` branch, which added sound-ish typing and native compilation and **became Hermes' main line ("Hermes V1")**. `shermes -O -o hello hello.js` compiles JS AOT to native. https://raw.githubusercontent.com/meta/hermes/static_h/README.md
- **Status**: Hermes V1 is the default engine in React Native 0.84 (11 Feb 2026) https://reactnative.dev/blog/2026/02/11/react-native-0.84 , but RN 0.82 notes say V1 "does not yet contain JS-to-native compilation (previously known as 'Static Hermes') or the JIT" https://reactnative.dev/blog/2025/10/08/react-native-0.82 . Versioning is now date-based (e.g. `260318099.0.0`). Typed mode "under active development and not ready for use".
- **Design**: untyped JS compiles natively, with modest gains. Typed JS (Flow is the better fit; TS is converted to Flow via an Amazon-contributed AST pass) gets "much better native code". **Soundness is enforced** with checked casts at typed/untyped boundaries and bounds-checked array indexing, and the README explicitly says TS's structural typing means a class type does not determine layout. Backend: emits C historically per talks (**UNVERIFIED** current: README does not name a backend).
- **Dynamic features**: Hermes historically has **no local `eval` semantics** (eval is indirect/global only) and no `with` in some modes (**UNVERIFIED** for V1). shermes links the Hermes VM and interpreter into the binary, so untyped/dynamic code still works.
- **Conformance**: Hermes ≈55% test262 (as cited in Porffor's 2024 post, which compares engines) https://goose.icu/porffor-50 (secondary). Hermes excludes some features by design.
- **Lesson**: the soundness-at-boundaries model (checked casts) is the right model for using TS types in tsllvm.

### 1.5 Porffor
- **What**: "100% AOT compiled JS engine/runtime", no interpreter, no JIT; JS → IR → **C** (also Wasm). Chose C to avoid an LLVM/Cranelift dependency. Alpha. One release per CI-green push. https://raw.githubusercontent.com/CanadaHonk/porffor/main/README.md, https://porffor.dev/
- **Dynamic features**: README historically listed "**No eval()/Function() etc (since it is AOT)**" as a limitation (per search snippet of https://github.com/CanadaHonk/porffor). Proxy/with status: **UNVERIFIED**.
- **Memory**: GC strategy not documented on the pages fetched. Recollection is that it historically had no GC (bump allocation): **UNVERIFIED**.
- **Conformance**: ~50% test262 in 2024 (https://goose.icu/porffor-50); 55.44% on CodSpeed's tracked run (undated) https://codspeed.io/CanadaHonk/porffor ; site claims 76.8% of 1,295 popular npm packages produce Node-matching output and 96.8% of Effect's test suite (self-reported) https://porffor.dev/
- **Relevance**: shows how far an interpreter-free JS compiler can get (about half of test262), and that eval is the wall it hits.

### 1.6 ts-aot (OffByOneStudios) and other small TS→LLVM compilers
- **ts-aot**: LLVM 18 AOT compiler for TS/JS; **NaN-boxing**, shape-based objects with inline slots, i64 integer specialisation, custom **mark-sweep GC with a 4 MB generational nursery and conservative stack scanning**, optional `--gc-statepoints` for precise roots, escape analysis. Self-reported: ES features 96% (221/230 of its own feature list), Node APIs 99% (1031/1040). 3,489 commits but only 19 stars, so likely AI-generated volume. https://github.com/OffByOneStudios/ts-aot
- **tsnative** (newcloudtechnologies, Linux-only TS→LLVM) https://github.com/newcloudtechnologies/tsnative ; **tscc** (Rust, LLVM 18) https://github.com/cowboycodr/tscc . Status/conformance: **UNVERIFIED**.
- Older attempts (ts-llvm, StaticScript, etc.) were subset compilers that stalled. They are not worth studying beyond noting that they stalled (**UNVERIFIED** individual status).

### 1.7 Hop / hopc (Manuel Serrano, Inria)
- Research AOT JS compiler (to Scheme/Bigloo → C). Showed AOT can approach JIT performance on many benchmarks using hidden classes, inline caches and type-specialised duplicates. https://www.cs.tufts.edu/~nr/cs257/archive/manuel-serrano/aot-js.pdf (ICFP 2021). It also introduced "Dynamic Property Caches" (CC 2020, https://users.cs.northwestern.edu/~robby/pubs/papers/cc2020-sf.pdf) and "JavaScript Sealed Classes" (ECOOP 2022, +19% average speedup, https://drops.dagstuhl.de/entities/document/10.4230/LIPIcs.ECOOP.2022.24). Hopc supports `eval` by **linking an interpreter** (**UNVERIFIED** from this pass; per Serrano's papers as recalled). Required reading for tsllvm's AOT tier.

### 1.8 Packagers, not compilers: Node SEA, Deno compile, `bun build --compile` (non-AOT)
- **Node SEA**: `node --build-sea sea-config.json` embeds a script plus an optional V8 startup snapshot and code cache into the node binary. Stability 1.1 "Active development" as of v25.9. https://nodejs.org/api/single-executable-applications.html
- **Deno compile / classic `bun build --compile`**: embed the source or bytecode plus the full engine (V8/JSC). Bun's pre-AOT bytecode mode: https://bun.com/docs/bundler/bytecode.md. These are **anti-patterns for tsllvm's goals** because the full VM ships and runs.

### 1.9 QuickJS-based: Javy, StarlingMonkey, LLRT, Elk (brief, anti-patterns)
- **Javy** (Bytecode Alliance) embeds QuickJS in Wasm; **StarlingMonkey** embeds SpiderMonkey in Wasm; **LLRT** (AWS) is a QuickJS-based Lambda runtime; **Elk** is a tiny embeddable JS interpreter. All of them are "ship an interpreter". https://github.com/bytecodealliance/javy, https://github.com/bytecodealliance/StarlingMonkey, https://github.com/awslabs/llrt, https://github.com/cesanta/elk (status not re-verified this pass).

### 1.10 Interpreters worth tracking for spec work: Boa, Kiesel
- **Boa** (Rust): v0.21 (Oct 2025) at 94.12% test262 https://boajs.dev/blog/2025/10/22/boa-release-21 ; ~96.1% reported mid-2026 by a secondary source (**UNVERIFIED**) https://www.issoh.co.jp/tech/details/3100/ . Its built-ins and Temporal crates (`temporal_rs`, shared with Kiesel and V8 per https://boajs.dev/) are **reusable stdlib components** for tsllvm.
- **Kiesel** (Zig): spec-faithful interpreter, https://codeberg.org/kiesel-js/kiesel . test262 numbers not found (**UNVERIFIED**).

### 1.11 Static-subset / Wasm compilers
- **AssemblyScript**: a TS-like language, not TS. It uses its own stdlib and Wasm, and requires types. https://github.com/AssemblyScript/assemblyscript
- **Static TypeScript (MakeCode)**: TS subset to ARM Thumb/VM for microcontrollers. Nominal classes, no eval. https://www.microsoft.com/en-us/research/publication/static-typescript/ (MPLR 2019, predates scope but still the canonical "sound subset" paper).
- **Wasmnizer-ts** (TS strict subset → WasmGC) https://raw.githubusercontent.com/web-devkits/Wasmnizer-ts/main/README.md ; **jawsm** (JS → WasmGC + EH + tail calls, Rust) https://github.com/drogus/jawsm ; **js2wasm** (@loopdive/js2, "research prototype") https://github.com/loopdive/js2 . WasmGC porting background: https://v8.dev/blog/wasm-gc-porting
- **GraalJS + Native Image**: AOT-compiles the *engine* (a Truffle interpreter) rather than the user program; targets ES2026. https://www.graalvm.org/dev/reference-manual/js/FAQ/

### 1.12 TypeScript 7 (Microsoft native port, ex-`tsgo`)
- Go port of `tsc`. **TS 7.0 GA on 8 July 2026**, ~10× faster; no programmatic API until 7.1. https://devblogs.microsoft.com/typescript/announcing-typescript-7-0/, https://www.infoworld.com/article/4194567/revving-up-microsofts-10x-faster-typescript-7.html
- **Relevance**: it is a compiler front end only. TS 6.0 was the last JS-based release, so tsllvm can't depend on the JS `typescript` package API long term. It must use TS 7's API when that ships (7.1), or a Go/IPC bridge, or its own checker. scriptc solved this by bundling a "self-hosted native parser and checker".

---

## 2. Python

### 2.1 CPython 3.13–3.15 JIT (copy-and-patch) and free-threading
- Copy-and-patch JIT added experimentally in 3.13 (2024). 3.15 reports ~8–9% mean speedup on x86-64 Linux and ~12–13% on Apple silicon. https://blog.python.org/2026/03/jit-on-track/, https://dev.to/mr_manushukla/python-315-upgrade-guide-lazy-imports-the-abi3t-wheel-break-and-a-jit-worth-8-9-4k0d (secondary)
- **The JIT is being removed.** In June 2026 the Steering Council paused it pending a standards-track PEP. PEP 836 "JIT Go Brrr" was published 3 July and **withdrawn 19 Oct 2026**. Removal is expected early in the 3.16 cycle. https://lwn.net/Articles/1102102/, https://peps.python.org/0836
- Free-threading (PEP 703) is no longer experimental as of 3.14 (PEP 779). The JIT never supported free-threading. https://blog.python.org/2026/03/jit-on-track/
- **Lesson**: a JIT bolted onto a VM whose semantics, C API and refcounting are fixed delivers single-digit gains and loses its maintainers.

### 2.2 PyPy / RPython
- Meta-tracing JIT generated from RPython interpreter; incremental generational GC. PyPy 3.11 releases v7.3.21–7.3.23 (Mar–May 2026). https://doc.pypy.org/release-v7.3.23.html . A PyPy 8.0.0 with Python 3.12 (19 Sep 2026) is reported only by a secondary source: **UNVERIFIED** https://wikidocs.net/blog/@pybo/31423/ . C-extension support goes through the slow `cpyext` emulation layer (well known, https://doc.pypy.org/en/latest/faq.html, not re-verified).

### 2.3 GraalPy (Truffle)
- Python on Truffle with partial evaluation, JIT via Graal, and Native Image AOT of the interpreter. Emulates the C API. https://github.com/oracle/graalpython (status not re-verified this pass).

### 2.4 Codon (Exaloop)
- **What**: Python-syntax AOT compiler to LLVM, with static type inference and generic monomorphisation. Very active: **v0.20.0 (8 Sep 2026) → v0.20.8 (23 Nov 2026)**. https://github.com/exaloop/codon/releases
- v0.20 moved toward CPython semantics: full Unicode strings, **insertion-ordered dict** (old one behind `-unordered-dict`), `int` unified with `Int[64]` (still fixed-width 64-bit, not bigint), plus `json`/`os`/`sys`/`pathlib`.
- Not a drop-in replacement: "a few of Python's dynamic features are disallowed", and some modules are missing. https://github.com/exaloop/codon . It uses a Boehm-style GC (https://docs.exaloop.io/codon/general/differences, **UNVERIFIED** current) and a CPython interop bridge (`@python`).
- Claims 10–100× over CPython single-threaded. https://github.com/exaloop/codon

### 2.5 Mojo (Modular, now Qualcomm)
- Python-syntax systems language on MLIR. **Mojo 1.0 released 11 Aug 2026** (Modular 26.5). It is a stability promise, but some core APIs are still unstable. https://modular.com/blog/modular-26-5-mojo-1-0-is-here, https://theregister.com/ai-and-ml/2026/08/12/modulars-mojo-programming-language-hits-10-milestone/5286545 . Qualcomm closed its acquisition of Modular 29 July 2026 (same sources). The stdlib is open source. Whether the compiler is open source is contested: Better Stack says Apache-2.0 on 18 Aug, while The Register (12 Aug) says it was still pending. **UNVERIFIED**.
- Uses ownership/ASAP destruction, no GC. Python interop goes through embedded CPython. It is **not** a Python implementation, and dynamic Python code runs in CPython.
- **Relevance**: the proof that MLIR works as a production substrate. Its "Python superset" positioning has not happened in practice.

### 2.6 SPy (Antonio Cuni)
- Statically-typed Python variant with an interpreter for development and a compiler (pipeline pyparse → redshift → cwrite → C → static exe, WASI via Zig) for speed. **Type annotations are enforced**. "Redshift" partially evaluates compile-time-known code (a staged "blue/red" model). Active in 2026 ("Inside SPy part 2" Mar 2026; EuroPython 2026 talk). https://github.com/spylang/spy, https://antocuni.eu/2026/03/25/inside-spy-part-2-language-semantics, https://ep2026.europython.eu/FRFEHE/
- **Relevance**: redshift-style compile-time evaluation of module-level dynamism (decorators, metaprogramming at import time) is a strong idea for tsllvm (cf. scriptc's "compile-time evaluator").

### 2.7 LPython
- AOT Python subset compiler (C++), sharing the ASR IR and LLVM/C/C++/Wasm backends with LFortran. Alpha, last noted release 0.21 (Phoronix, date unclear). https://github.com/lcompilers/lpython, https://Phoronix.com/news/LPython-0.21-Released . Status in 2026: **UNVERIFIED** (activity appears low).

### 2.8 mypyc, Cython, Nuitka (CPython-extension compilers)
- **mypyc**: compiles type-annotated Python to CPython C extensions. It is used by mypy and black. It keeps full CPython interop and falls back to generic C-API ops for untyped code. https://github.com/mypyc/mypyc
- **Cython**: Python superset to C extension. It is the de facto path for C-API code. https://cython.org
- **Nuitka**: whole-program Python to C, linked against libpython. It is highly compatible because CPython is the runtime. https://en.wikipedia.org/wiki/Nuitka, https://nuitka.net
- All three rely on CPython being present: CPython does exec/eval, frame introspection and C extensions. They are "accelerators", not replacements. **Important pattern**: compiled code and the reference runtime share one object model, so dynamic features stay correct by construction.

### 2.9 Cinder / CinderX / Static Python (Meta)
- CinderX is now an extension for **stock CPython 3.14** (previously a fork for 3.10–3.12). It includes the method JIT and **Static Python** ("a stricter form/subset of Python, for type safety and optimization"). Latest seen on PyPI: 2026.6.2.0. https://pypi.org/project/cinderx/2026.6.2.0/
- Static Python enforces types at module boundaries and uses slotted classes with vtables. https://github.com/facebookincubator/cinderx (details from memory, **UNVERIFIED** current).

### 2.10 Pyston
- Fork of CPython with JIT (DynASM). Development halted ~2023. **UNVERIFIED** exact date. https://github.com/pyston/pyston

### 2.11 Numba, Pythran, Shedskin, newcomers
- **Numba**: LLVM JIT for a numeric subset of Python. Unsupported code raises in nopython mode, and object mode falls back to CPython. https://numba.pydata.org
- **Pythran**: AOT numeric Python subset to C++. https://github.com/serge-sans-paille/pythran
- **Shedskin**: implicitly statically typed Python subset to C++ via whole-program type inference, Boehm GC. https://github.com/shedskin/shedskin
- **2026 newcomers**:
  - **pyscriptc** (annotated Python → native, falls back to a host CPython for unsupported code) https://pypi.org/project/pyscriptc/0.6.1/
  - **pycc** ("AI-native experiment", typed Python 3.14 → Rust/LLVM) https://github.com/rotnov/pycc
  - **python-to-binary** (direct ELF/Mach-O emission, or bundling CPython) https://pypi.org/project/python-to-binary/0.1.1/
  - All three are experimental, and their quality is **UNVERIFIED**.

---

## 3. Lua

- **LuaJIT**: trace JIT plus a fast interpreter. NaN-boxing (GC64 mode). Rolling 2.1 releases. Lua 5.1 semantics only, with selected 5.2 features. https://luajit.org/status.html (not re-fetched).
- **LuaJIT Remake / Deegen** (Haoran Xu): a *generator* that builds interpreter + baseline JIT from semantic descriptions in C++ via LLVM ("copy-and-patch"-style stencils). The baseline JIT is on average 360% faster than PUC Lua and 33% slower than LuaJIT's optimizing JIT, and it beats LuaJIT on 13/44 benchmarks. It does inline caching. **No optimizing tier yet.** PLDI 2025. https://arxiv.org/abs/2411.11469, https://sillycross.github.io
- **Pallene**: statically typed AOT sister language for Lua that emits C against the Lua 5.4 internal API, sharing the Lua GC and values. No stable release. https://github.com/pallene-lang/pallene
- **Ravi**: Lua 5.3 derivative with optional types and a JIT. Largely dormant (**UNVERIFIED**). https://github.com/dibyendumajumdar/ravi
- **Terra**: a low-level staged language embedded in Lua, LLVM-backed, using Lua for metaprogramming. https://terralang.org
- **Luau (Roblox)**: interpreter plus **native code generation** (opt-in per script with `--!native`). It guesses likely types and treats annotations as hints. "Incorrect type annotations should never create correctness issues… may result in slower execution". Functions it can't lower stay interpreted. 0.705 released Jan 2026. https://create.roblox.com/docs/luau/native-code-gen, https://devforum.roblox.com/t/luau-native-code-generation-preview-studio-beta/2572587

---

## 4. Ruby

- **YJIT**: Lazy Basic Block Versioning (Chevalier-Boisvert). It is in CRuby and side-exits to the interpreter. speed.ruby-lang.org shows YJIT 4.1.0dev about 94% faster than the interpreter (geomean). https://speed.ruby-lang.org/
- **ZJIT**: new method JIT in **Ruby 4.0 (25 Dec 2025)**, compiled in but off by default. It uses an SSA HIR → LIR pipeline. Guard failures side-exit to the interpreter, and it plans to recompile based on side-exit profiles. Each effectful op flushes locals to the VM frame so `Binding`/introspection works. It is faster than the interpreter but not yet YJIT. https://bernsteinbear.com/blog/launch-zjit/, https://www.ruby-lang.org/en/news/2025/12/25/ruby-4-0-0-released/
- **TruffleRuby**: Truffle/Graal partial-evaluation JIT. It has its own versioning (33.0 Jan 2026, 34 Apr 2026, Ruby 3.4 compatible) and claims ~97% of ruby/spec, the highest of the alternative Rubies. It is the "fastest on yjit-bench" but needs long warmup. https://github.com/oracle/truffleruby, https://www.graalvm.org/ruby/
- **Sorbet Compiler (Stripe)** — postmortem: an LLVM AOT compiler for Sorbet-typed Ruby that produced C extensions **running on the existing CRuby VM**. Claimed 22–170% faster on Stripe's production API traffic. https://sorbet.org/blog/2021/07/30/open-sourcing-sorbet-compiler . Development effectively stopped by early 2022. The author said it was "still not a project that we would encourage anyone to use" https://blog.jez.io/old-compiler-notes . Upstream had no interest because "Ruby maintainers… do not want to force static typing" (sorbet.org post). A formal postmortem was not found (**UNVERIFIED**). Inferred lessons: VM-coupled AOT is bounded by VM call/frame overheads, and typed-subset gains apply only where annotations are pervasive.
- **Spinel (Matz, 2026, built with Claude Code)**: Ruby → Prism AST → whole-program type inference (fixpoint over params/returns/ivars) → a single C file → `cc`. It has its own GC, value-type promotion of small immutable classes to stack structs, inlining, DCE and FFI. **No eval, no threads, no runtime metaprogramming (defining methods at runtime), UTF-8 only.** It won't run Rails. Self-reported 11.6× vs miniruby. Presented at RubyKaigi 2026. https://github.com/matz/spinel, https://www.theregister.com/devops/2026/05/06/ruby-inventor-matz-working-on-native-compiler-with-ai-help/5230532, https://intertwingly.net/blog/2026/06/19/Spinel-on-Rails.html
- **Natalie**: Ruby AOT compiler, now "**using LLVM** with a C++ runtime" (earlier versions emitted C++). It needs host MRI to run the compiler, imports ruby/spec specs incrementally, and is a WIP. https://raw.githubusercontent.com/natalie-lang/natalie/master/README.md
- **Crystal**: Ruby-like syntax, a separate statically typed language with global type inference, LLVM and Boehm GC. It is not Ruby. https://crystal-lang.org
- **Artichoke**: Ruby in Rust, embedding mruby for the VM core. https://github.com/artichoke/artichoke (status **UNVERIFIED**).
- **mruby compilers** (mrbc to bytecode, mruby/c) are bytecode, not native. Survey of all Ruby compilers: https://github.com/ruby-compiler-survey

---

## 5. Cross-language reference designs

- **Julia**: LLVM plus method specialization on concrete argument types, a JIT on first call, a non-moving generational mark-sweep GC, and world-age invalidation for redefinition. Julia 1.12 `--trim` / JuliaC.jl gives ~1 MB static binaries but **requires type-stable code without reflection**, and it is experimental. https://juliahub.com/blog/new-ways-to-compile-julia-blog, https://discourse.julialang.org/t/static-compilation-in-julia/124416. Julia is the best model for "JIT that re-specializes at the IR level": its world-age counter plus backedge invalidation is the mechanism tsllvm wants for monkey patching.
- **GraalVM Native Image & Truffle**: closed-world AOT of Java, including Truffle interpreters. A guest language gets "AOT" only by AOT-compiling its interpreter, with runtime partial evaluation for hot code. GraalVM CE 25.1.3 got a hello world down to 6.5 MB. https://phoronix.com/news/GraalVM-Community-25.1.3, https://www.graalvm.org/release-notes/25.1/
- **Nim**: ORC = RC plus a cycle collector, with move semantics and compile-time destructor injection. https://nim-lang.org/docs/mm.html
- **Koka**: Perceus precise RC with reuse analysis ("functional but in-place"). https://www.microsoft.com/en-us/research/publication/perceus-garbage-free-reference-counting-with-reuse/
- **Lean 4**: RC with destructive in-place updates when RC=1 ("Counting Immutable Beans"). https://arxiv.org/abs/1908.05647
- **Roc**: Perceus-style RC, no tracing GC. https://www.roc-lang.org
- **Lobster**: compile-time RC elision (ownership inference). It has about 95% fewer RC ops than naive RC (per author, **UNVERIFIED** number). https://aardappel.github.io/lobster/memory_management.html
- **Vale**: generational references plus regions. https://vale.dev
- **Inko**: single ownership plus runtime-checked borrows. https://inko-lang.org
- **Gleam**: compiles to Erlang or JS only, no native backend. https://gleam.run
- **Elixir**: gradual set-theoretic types (Castagna et al.) being added to the compiler. https://elixir-lang.org/blog/ (details **UNVERIFIED** in this pass).
- **Wasm-GC**: standardised. Using it hands memory management to the host, and JS/TS compilers targeting it still need their own object model on top of GC structs. https://v8.dev/blog/wasm-gc-porting

---

## 6. Comparison table

| Project | Lang | Status (latest seen) | Front/IR | Backend | Value repr | Object model | Memory | Interp/VM fallback? | eval / new Function / exec | Conformance |
|---|---|---|---|---|---|---|---|---|---|---|
| scriptc (Vercel Labs) | TS/JS | v0.2.x, Sep–Nov 2026, experimental | TS checker → typed IR | LLVM (C removed in 0.2.0) | typed unboxed + dynamic values; f64 default; UTF-8 strings | static layouts from types; dynamic tier w/ runtime lookup | RC + cycle collector | Dynamic tier (was QuickJS-ng, now native generic code) | rejected or dynamic tier | none published |
| Perry | TS/JS | active 2026, 17k commits | SWC → HIR | LLVM (was Cranelift) | NaN-boxing | shapes; frozen built-ins | generational GC + escape analysis | linked interpreter for runtime eval; optional V8 | const strings AOT, rest interpreted | ~97% Node test suite (self) |
| Bun AOT | TS/JS | canary/experimental Oct–Nov 2026 | Bun parser → SSA + whole-program Link | custom x64/arm64 backend | JSC JSValue | JSC Structures, no butterfly; frozen built-ins | JSC GC | LLInt for code strings; no OSR | interpreted by LLInt | n/a (JSC base) |
| Static Hermes | JS/Flow/TS | V1 default in RN 0.84; shermes typed mode not ready | Hermes IR | native (C/LLVM: UNVERIFIED) | NaN-boxed HermesValue | hidden classes; sound typed classes | Hades GC | yes, Hermes VM linked | limited (Hermes) | ~55% test262 (secondary) |
| Porffor | JS/TS | alpha, continuous | own IR | C / Wasm | UNVERIFIED | UNVERIFIED | UNVERIFIED (historically no GC) | none | unsupported | ~50–55% test262 |
| ts-aot | TS/JS | active, tiny community | own | LLVM 18 | NaN-boxing | shapes + inline slots | mark-sweep + nursery, conservative | UNVERIFIED | UNVERIFIED | self-tests only |
| Hopc | JS | research | Scheme | Bigloo → C | tagged | hidden classes, sealed classes | Boehm (UNVERIFIED) | interpreter for eval (UNVERIFIED) | via interp | high (papers) |
| CPython JIT | Py | being removed (PEP 836 withdrawn Oct 2026) | uops trace | copy-and-patch | PyObject* | CPython | RC + cycle GC | interpreter | yes | reference |
| PyPy | Py | 7.3.23 (May 2026) | RPython tracing JIT | own | boxed/unboxed in traces | maps | incremental generational GC | interpreter | yes | very high |
| Codon | Py-like | v0.20.8 Nov 2026 | Codon IR | LLVM | static unboxed | static classes | Boehm GC (UNVERIFIED) | no (CPython bridge opt.) | disallowed | subset |
| Mojo | Py-like | 1.0 Aug 2026 | MLIR | LLVM/MLIR | static | structs/traits | ownership/ASAP | CPython for Python code | via CPython | n/a |
| SPy | Py variant | active 2026 | redshift → C | C (cc/Zig) | static | static | UNVERIFIED | interpreter for dev only | no | subset |
| mypyc / Nuitka / Cython | Py | active | CPython C API | C | PyObject* | CPython | CPython RC | CPython itself | via CPython | very high |
| CinderX / Static Python | Py | 2026.6.2.0 | JIT HIR | native JIT | PyObject*, primitives | slots+vtables | CPython RC | CPython | via CPython | high |
| LuaJIT | Lua 5.1 | rolling 2.1 | trace IR | own | NaN-boxing | tables | incremental GC | interpreter | yes (load) | 5.1 |
| Deegen/LJR | Lua 5.1 | research, PLDI'25 | generated | LLVM-generated stencils | NaN-boxing | tables + IC | GC | interpreter + baseline JIT | yes | 5.1 |
| Pallene | Lua-typed | no stable release | own | C (Lua API) | Lua TValue | Lua tables | Lua GC | Lua VM | via Lua | subset |
| Luau native | Luau | 0.705 Jan 2026 | Luau IR | x64/arm64 | TValue | tables | incremental GC | interpreter | `loadstring` gated | Luau |
| YJIT / ZJIT | Ruby | Ruby 4.0 Dec 2025 | LBBV / SSA HIR | own | VALUE | shapes | CRuby GC | interpreter | yes | reference |
| TruffleRuby | Ruby | 34 (Apr 2026) | Truffle AST | Graal | boxed/unboxed | shapes | JVM/SVM GC | interpreter | yes | ~97% ruby/spec |
| Sorbet compiler | Ruby | dormant since ~2022 | Sorbet → LLVM | LLVM (C ext) | VALUE | CRuby | CRuby GC | CRuby VM | via VM | n/a |
| Spinel | Ruby subset | experimental 2026 | Prism → whole-prog TI | C | inferred static | inferred + value types | own GC | none | unsupported | subset |
| Natalie | Ruby | WIP | own | LLVM + C++ rt | UNVERIFIED | own | UNVERIFIED | none | UNVERIFIED | ruby/spec partial |
| Julia | Julia | 1.12 `--trim` exp. | Julia IR → LLVM | LLVM | boxed/unboxed by inference | structs | gen. non-moving GC | JIT (no interp in prod) | `eval` → JIT | n/a |

---

## 7. How each handles the "impossible" features

### eval / new Function / exec / loadstring
- **Compile constant strings at build time**: scriptc (compile-time evaluator), Perry, Bun AOT (and Bun uses the compiled version when the runtime string matches). This is cheap, and tsllvm should do it.
- **Interpret at runtime**: Perry ("linked interpreter, no full parity"), Bun AOT (LLInt, no JIT), Hermes/shermes (VM), Hopc (UNVERIFIED), all CPython-based tools.
- **JIT at runtime**: Julia (eval → type inference → LLVM). **This is the only model compatible with tsllvm's "no interpreter" rule**: ship the compiler (MLIR/LLVM or a fast baseline backend) in the binary and compile code strings on demand.
- **Reject**: Porffor, scriptc `--tier=static-only`, Codon, Spinel, SPy, LPython, Static TypeScript.

### Proxy / Reflect
- Perry: "partial; doesn't cover every dynamic object access". Bun AOT: full via JSC, but Proxy objects widen types. scriptc: **UNVERIFIED**. The common technique is a separate "exotic object" slow path that is excluded from shape speculation.

### `with`, sloppy-mode scope dynamism
- Rarely documented. Engines either unsupported (Static TS, Hermes in some modes: UNVERIFIED) or use runtime-resolved scope objects. For tsllvm, `with`/sloppy direct `eval` should force the enclosing function into a "dynamic scope" compilation mode (heap-allocated environment records).

### Prototype mutation / monkey patching of built-ins
- **Convergent 2026 deviation**: Perry and Bun AOT both **freeze existing built-in prototype members** (replacing/deleting throws `TypeError`). Adding new members is allowed, except on `Object.prototype`. This breaks some polyfills and shims, so both say to use `??=` instead. https://bun.com/docs/compiler/compatibility.md, Perry limitations doc.
- Perry: `obj.__proto__ = x` doesn't change the prototype (spec bug).
- Julia: redefinition is allowed and **invalidates dependent compiled code via backedges / world age**. That is the faithful approach and needs a JIT.
- Ruby JITs (YJIT/ZJIT/TruffleRuby): method redefinition invalidates compiled code via assumption registration, then side-exits.
- Luau: type guesses are guarded, and a wrong guess makes code slower, never incorrect.

### Dynamic import / require of unknown modules / plugin loading
- Bun AOT, Perry and scriptc all resolve the module graph at build time. Computed specifiers emit warnings, and modules outside the graph fail at runtime. Perry explicitly says runtime-installed plugins are unavailable, "use the Bun distribution". `require.cache`/loader hooks are ignored (Bun).

### Reflection / frame introspection (`Function.prototype.toString`, stack traces, `sys._getframe`, `Binding`)
- Bun: `toString` returns the original source (stored in the image, optional `--no-compile-function-source`). Stack traces keep frames, and positions go in external sourcemaps.
- Perry: stack frames have no line/column, and inlined frames aren't reconstructed.
- ZJIT: flushes locals to the VM frame before every effectful op so `Binding#local_variable_get` works. That is the cost of faithful introspection.
- Julia `--trim`: reflection is disallowed.

### `method_missing`, `define_method`, metatables, `__getattr__`
- Spinel: no runtime method definition. Codon/SPy: no dynamic attribute protocols beyond static classes (UNVERIFIED in detail). Luau/LuaJIT: metatables handled by the interpreter/trace JIT with guards. TruffleRuby: full support via dispatch-chain inline caches.

### C extensions / native addons
- Python: only CPython-based tools (mypyc, Cython, Nuitka, CinderX) have full support. PyPy/GraalPy emulate the C API (cpyext), which is slow. Codon/Mojo call into an embedded CPython.
- JS: Bun AOT supports native addons. Perry needs a Node-API host, explicit authorisation and a matching binary. V8/NAN addons are unsupported.
- Ruby: Sorbet compiler output *was* a C extension. TruffleRuby emulates the C API.
- **For tsllvm**: the Python C API (and N-API for Node) effectively force a PyObject*-compatible / RC-compatible object layout at the boundary, or a handle-based emulation layer (HPy-style).

---

## 8. Lessons / anti-patterns for tsllvm

**Lessons (do this):**
1. **Use TS types to speculate, never to drop checks** (Bun AOT; Static Hermes checked casts; Luau "wrong annotations never cause incorrect behaviour"). TS is unsound, so a design that trusts annotations will miscompile real npm code.
2. **Do whole-program inference over the full module graph, including npm deps** (Bun Link fixpoint, Spinel fixpoint, Codon, Shedskin). Inferred facts beat declared types.
3. **Have deopt-free fallback shapes in AOT code**: Bun's diamond/loop-version/SlowBody scheme gives correctness without OSR. tsllvm's AOT tier can use the same scheme, with the IR-level JIT re-specialising later.
4. **Compile-time evaluation of module top level** (scriptc compile-time evaluator, SPy redshift, constant eval strings in Perry/Bun). Most "dynamic" JS/Python happens at import time.
5. **Invalidation via dependency tracking** (Julia world age + backedges; Ruby JIT assumptions) is how to support monkey patching faithfully without an interpreter. Compiled code registers its assumptions, and a mutation recompiles at the IR level.
6. **RC + cycle collection, plus static RC elision**, is a viable non-tracing design (scriptc, Nim ORC, Perceus in Koka/Lean/Roc, Lobster). Plan for an `Acyclic`/`ProgramLifetime`-style classification (scriptc) inferred automatically. Note that Perry and ts-aot both chose a generational GC for throughput, and scriptc's object-heavy results were weak. RC overhead is a real risk on allocation-heavy JS.
7. **Embed the stdlib/built-ins from spec-faithful sources** (Boa/Kiesel/temporal_rs components, test262, Node's own test suite as Perry uses). Measure conformance publicly, which most competitors don't.
8. **Use the TS 7 (Go) checker or your own.** The JS `typescript` API is end-of-line at 6.0.

**Anti-patterns (avoid):**
1. **Shipping an interpreter or engine** (Javy/LLRT/Deno compile/Node SEA/Bun bytecode; also scriptc ≤0.1's QuickJS-ng island). Perry's "linked interpreter" and Bun's LLInt for eval fall here too, and tsllvm explicitly forbids it.
2. **Silent spec deviations for convenience**: UTF-8 strings (scriptc), declaration-order `Object.keys` (scriptc), `__proto__` assignment as a plain property (Perry), frozen built-ins (Perry, Bun). If tsllvm deviates, it should be opt-in and diagnosable (like Bun's `--explain`).
3. **Subset language marketed as the language** (Codon, LPython, Mojo's "superset", AssemblyScript, Static TypeScript, Spinel, Crystal). These are useful, but they are not faithful.
4. **A JIT bolted onto a fixed VM** (CPython JIT: ~5–13% gains, then removal; Pyston; Sorbet compiler on CRuby: VM-bound gains, dormant). If the object model and calling convention aren't owned by the compiler, the ceiling is low.
5. **f64-only numbers without integer inference** (scriptc, criticised by Pizlo). Integer range analysis is core to fast JS.
6. **Build-time module graph only, with no story for plugins** (Perry, Bun). Real apps load code dynamically (OpenCode plugins are a concrete example in Perry's docs). The JIT-at-IR-level must also handle "new module arrives at runtime".
7. **Commit-count-driven AI-generated compilers without conformance suites** (several 2026 repos with thousands of commits and few users, e.g. ts-aot, possibly Perry). Treat their self-reported percentages as unverified. Use test262 / CPython's test suite / ruby/spec as the bar.
8. **Untyped code as a second-class citizen**: scriptc (7.5× slower than Node on a best case, 18k vs 70k req/s when Hono went dynamic) and Bun ("untyped code may be slower than under the JIT"). Most npm code is effectively untyped. tsllvm's JIT tier exists to fix this, and it must be competitive with V8/JSC baseline tiers on untyped code or users will stay on Node.

---

## 9. Open questions / UNVERIFIED items to chase next
- scriptc: is QuickJS fully removed in v0.2.x? test262 numbers? Proxy/with/eval behaviour. Read https://scriptc.dev/llms.txt beyond offset 100000.
- Bun AOT: which stable version ships it, and is the compiler source in oven-sh/bun?
- Static Hermes: current backend (C vs LLVM), typed-mode release date, test262 for V1.
- Porffor: current GC strategy and test262 percentage.
- Mojo compiler open-sourcing (Aug 2026 claim conflict).
- PyPy 8.0 / Python 3.12 (secondary source only).
- Hopc eval strategy (confirm from Serrano's papers).
