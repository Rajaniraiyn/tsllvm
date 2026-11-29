# 10 — JS/TS AOT/native projects, verified against source (2026-11-29)

Method: blobless/shallow clones (read-only, nothing built or executed) under
`scratchpad/clones/<name>`, plus `gh` reads of PRs, issues, CI runs and releases. Every claim cites a
file at a commit, a PR/issue, or a CI run. In-repo docs (`docs/*.md`) are used only where code
corroborates them or where they are the project's own test/result data; such places are flagged.
**UNVERIFIED** marks anything not confirmed from primary sources.

| Repo | HEAD examined |
| --- | --- |
| oxc-project/tsrs | `312ffc5304fd` (2026-11-29) |
| facebook/hermes `static_h` (default branch) | `4ec7194160be` (2026-11-27) |
| CanadaHonk/porffor | `09fd45a0898e` (2026-11-28) |
| PerryTS/perry | `8a89f68cdb02` (2026-11-29) |
| vercel-labs/scriptc | `ddbbc1e30b7a` (2026-11-28), package version 0.4.17 |
| oven-sh/bun | `618c2546e60b` (2026-11-28); AOT engine in oven-sh/WebKit |
| manuel-serrano/hop | `b9d67b94b05c` (2026-11-18) |

---

## 1. oxc-project/tsrs (PRIORITY)

### 1.1 What it is

- A **function-by-function Rust port of microsoft/TypeScript's Go compiler** (tsgo), pinned to TS
  `7.1.0-beta` at commit `3e9236361fa9` (`Cargo.toml` `[workspace.metadata.typescript]`). File-level
  mapping such as `checker.go` lines 1–2172 to `checker_01.rs` is in `docs/CHECKER.md`. Each Rust fn
  carries a `// checker.go:NNNNN` comment, e.g. `get_type_at_location` at `crates/tsrs_checker/src/checker_15.rs:3184`.
- Repo created 2026-10-01 (`gh repo view`). The first commit, `b7daba3b` on 2026-09-30, is
  "Workspace skeleton, arena pointer, porting guide". 2,204 commits. Top authors are M. Schwenk
  (~1,350), Boshen (361) and github-actions (304), plus Cloudflare and Notion e-mail domains
  (`git shortlog`). Port upgrades are automated: `.github/workflows/port-typescript.yml` polls
  `typescript@next` hourly and opens a PR that advances the pin (`docs/PORT_AUTOMATION.md`).
- License Apache-2.0. `rust-version = "1.100"`, toolchain `1.100.1` (`rust-toolchain.toml`). This
  is **identical to tsllvm's toolchain** (`/Cargo.toml`, `mise.toml`).

### 1.2 Architecture (from code)

43 workspace crates (`crates/`). The ones that matter for embedding:

| Crate | Role |
| --- | --- |
| `tsrs_core` | `P<T>` arena pointer, compiler options, `jsnum`, collections |
| `tsrs_ast` | tsgo's AST (own node kinds, 24-byte `Node`, `ast.rs:535-542`) |
| `tsrs_scanner`, `tsrs_parser`, `tsrs_binder` | TS's own scanner, parser and binder |
| `tsrs_checker` | the checker: `Checker`, `Type`, `Signature`, `TypeFlags` |
| `tsrs_compiler` | `Program`, `ProgramOptions`, `new_program`, checker pool |
| `tsrs_tsoptions` | tsconfig parsing, `new_parsed_command_line` |
| `tsrs_vfs` | `FS` trait (`vfs.rs:8`), OS FS, bundled `lib.*.d.ts` (`bundled/embed.rs`) |
| `tsrs_astnav` | position → node (`get_token_at_position`, `get_touching_token`, `get_start_of_node`) |
| `tsrs_api*`, `tsrs_lsp`, `tsrs_ls`, `tsrs_lint` | Node API server, LSP, type-aware lint |

**It does not consume oxc's AST or semantic model at all.** `Cargo.lock` has zero `oxc_*`
packages. The only oxc touchpoint is numeric-literal conversion code aligned with
`oxc_parser/src/lexer/number.rs` (`notes/perf-oxc-numbers.md`). The oxlint integration
(`oxlint --type-aware --type-check`) runs tsrs as a **separate headless process**. The framed
protocol is ported from tsgolint (`crates/tsrs_lint/src/protocol.rs:1`), and tsrs re-parses
the files itself. So "how it consumes oxc AST/semantic" has a one-word answer: it doesn't.
Positions are `u32` **UTF-8 byte offsets** (`docs/AST.md:52`, `docs/PORTING.md:213-214`), the same
unit as `oxc_span::Span`. A byte-span join is the only bridge between the two trees.

Memory model (`crates/tsrs_core/src/ptr.rs:1-16`, `reserve.rs`, `build.rs`):
- `P<T>` is a `Copy` pointer into a **process-lifetime leak arena**. Destructors never run.
  Identity equality applies, like Go pointers.
- On unix, with the default `cfg(compressed_ptrs)` (`build.rs`), `P<T>` is a **32-bit handle**: an
  offset from a single **32 GiB `MAP_NORESERVE` reservation at a fixed address** (64 TiB + 4 GiB).
  It aborts if that range is taken. Open issue **#1134** reports this abort on arm64 with a 39-bit
  VA. The `plain-ptrs` feature disables compression.
- "Values are only mutated by the thread that created them… `P<T>` is therefore declared
  `Send + Sync`" (`ptr.rs:13-16`). Open issue **#646** tracks this: "Track sound lifetimes,
  avoidable unsafe, and memory leaks".
- `Checker` methods all take `&mut self` (`docs/CHECKER.md`). Types from different checkers must
  not be mixed (`program.rs` comment above `get_type_checker_for_file`, line ~1205).

### 1.3 Public query API (real signatures at `312ffc53`)

Program side (`crates/tsrs_compiler/src/program.rs`, `host.rs`):
- `pub fn new_program(opts: ProgramOptions) -> &'static Program` (`program.rs:523`)
- `ProgramOptions::new(config: P<ParsedCommandLine>, host: Arc<dyn CompilerHost>)` (`:94`). It has
  public fields `single_threaded: Tristate`, `checker_regions`, … (`:50-90`).
- `Program::bind_source_files(&self)` (`:1156`), `get_source_file(&str) -> Option<P<SourceFile>>` (`:3101`)
- `Program::get_type_checker_for_file(&self, &Context, P<SourceFile>) -> CheckerHandle` (`:1210`).
  It has `_exclusive` and `for_each_checker_group` variants. `CheckerHandle: DerefMut<Target=Checker>`
  (`checkerpool.rs:71,82`).
- `new_compiler_host(cwd, Arc<dyn FS>, default_lib_path, ext_cfg_cache, trace, content_mapper) -> Arc<dyn CompilerHost>` (`host.rs:72`)
- `tsrs_tsoptions::new_parsed_command_line(P<CompilerOptions>, Vec<String>, Vec<ProjectReference>, ComparePathsOptions)` (`parsedcommandline.rs:101`)

Checker side (`crates/tsrs_checker/src/exports.rs`, a port of tsgo `exports.go`, plus others):
- `get_type_at_location(&mut self, node: P<Node>) -> P<Type>` (`checker_15.rs:3184`)
- `get_symbol_at_location_exported(&mut self, P<Node>) -> Option<P<Symbol>>` (`checker_15.rs:2410`)
- `get_type_of_symbol(&mut self, P<Symbol>) -> P<Type>` (`checker_08.rs:2543`)
- `get_resolved_signature_exported(&mut self, P<Node>) -> P<Signature>` (`exports.rs:370`),
  `get_return_type_of_signature_exported` (`:329`), `get_signatures_of_type_exported` (`:244`)
- `get_properties_of_type_exported(&mut self, P<Type>) -> &'static [P<Symbol>]` (`:188`),
  `get_property_of_type_exported(t, &str)` (`:~155`)
- `get_apparent_type`, `get_base_constraint_of_type_exported`, `get_widened_type`, `get_non_nullable_type`,
  `is_type_assignable_to`, `is_array_type_exported`, `is_tuple_type_exported`
- `type_to_string_exported(&mut self, P<Type>) -> String` (`printer.rs:59`)
- `Type { pub flags: Cell<TypeFlags>, pub id: TypeId, … }` (`types.rs:1193`). `TypeFlags` uses Go
  names (`Number`, `NumberLiteral`, `NumberLike`, `StringLike`, `BooleanLike`, `BigIntLike`, `Object`,
  `Union`, `Any`, `Unknown`, …; `types.rs:838-905`). `is_type_any(Option<P<Type>>)` is at `utilities.rs:349`.

The API is a **mechanical port surface, not a designed library API**. Methods are suffixed
`_exported`, use Go-shaped arguments and `&'static` lifetimes, and have no semver promise.
Issue **#1029** ("How to embed tsrs in rust code?") was closed by a triage bot as "not a bug".
It got no docs. Issue **#1117** (open) is an external team embedding tsrs in `wasm32-wasip1`. It
rebuilds the driver from `ConfigHost`, `new_compiler_host`, `new_program`, `for_each_checker_group`
and `get_semantic_diagnostics_with_checker`, and says "Any of them can change shape in a release".
The in-repo reference consumers are `crates/tsrs_lint/src/engine.rs:594-626`, which shows program
construction, and `crates/tsrs_testrunner/src/types_dump.rs` plus `type_symbol_baseline.rs:245-273`,
which are the `.types` baseline walker: they call `get_type_checker_for_file`, then
`get_type_at_location` on every expression.

### 1.4 Crates and versions (crates.io API, 2026-11-29)

All crates are published, including `tsrs_checker`, `tsrs_compiler`, `tsrs_ast`, `tsrs_astnav`,
`tsrs_vfs`, `tsrs_tsoptions` and `tsrs_core`. The workspace pins `7.1.0-beta.tsrs6` (`Cargo.toml:79+`).
`tsrs_checker` versions: 0.24.0 (11-11), 7.1.0-beta.tsrs1 (11-12), tsrs2 (11-16), tsrs3 (11-18),
tsrs4 (11-20), tsrs5 (11-23), tsrs6 (11-29). That is **six releases in 18 days**. README notes
that `tsrs10` sorts before `tsrs9` under SemVer.

### 1.5 Conformance (in-repo harness + CI)

- Harness: `crates/tsrs_testrunner`, a port of tsgo `internal/testrunner`. It runs upstream's
  conformance and compiler fixtures from a `ts-ref/` checkout of the pinned microsoft/TypeScript
  commit. It compares error, `.types`, `.symbols`, `.js`, `.d.ts`, `.js.map` and `.sourcemap.txt`
  baselines. The CI `conformance` job runs `tsrs_determinism conformance --tsrs-test target/ci/tsrs-test`
  (`.github/workflows/ci.yml:123-166`). Determinism shards and a Fourslash (LSP) gate run beside it.
- Results are **not stored as a file in the repo**. They are CI artifacts (`conformance-results`).
  CI run **46283655338** on HEAD `312ffc53`: `Conformance`, `Determinism` (shards 1–6), `Fourslash`,
  `Node API clients and parity` and `ThreadSanitizer` all `success`. The separate
  `repo-conformance.yml` run 46283655157 (1,000 popular repos vs pinned tsgo) **failed** in its
  `build` job, and its `compare` step was skipped. The prior two runs succeeded.
- Recorded counts (in-repo docs, consistent with the CI gate design): 13,700 error baselines and
  12,998 `.types`/`.symbols` baselines matching (`docs/COMPATIBILITY.md` table; `docs/STATUS.md`
  "2026-10-25: 0.19.0 beta refresh"). The `.types` match is the property tsllvm cares about,
  because it is exactly `get_type_at_location` per expression.
- Determinism caveat: "Default mode preserves the pinned TypeScript compiler's checker behavior,
  including known diagnostic differences when checker count or file order changes". This comes
  from TS itself. Union member order and type ids depend on check order.

### 1.6 Performance (self-reported, in-repo data)

From `bench/RESULTS.md` (`e6e6aea4`, 2026-10-28; tsrs 0.20.1 vs TS 7.1 beta Go, M3 Max):
default mode is 1.8–4.2× faster than tsgo, `--fast` is 1.7–6.6× faster, and peak RSS is about 2.3–2.6× lower.
The small single-file "Compiler" project checks in 0.09 s. This is self-measured, but it is
reproducible from `bench/`. For tsllvm the cost is negligible next to LLVM codegen.

### 1.7 How to query types for an expression / identifier / call

1. Build a `Program` (in-memory `FS` impl + `new_parsed_command_line` with `allowJs`, `noEmit`,
   `checkers: Some(1)` or `single_threaded = Tristate::True` for determinism). Bind it.
2. `let mut c = program.get_type_checker_for_file(&Context::default(), sf);`
3. Walk the tsrs AST of `sf`, or locate a node from a byte offset with
   `tsrs_astnav::get_touching_token`. Note that a tsrs `pos` includes leading trivia. Use
   `get_start_of_node(node, sf, false)` for the oxc-comparable start.
4. Expression → `c.get_type_at_location(node)`. Identifier → `get_symbol_at_location_exported`
   then `get_type_of_symbol`. Call → `get_resolved_signature_exported(call)` then
   `get_return_type_of_signature_exported`. Object shape → `get_apparent_type` then
   `get_properties_of_type_exported`, in declaration order.
5. JS files: TS 7's JS inference applies (constructor `this.x =` expandos in
   `checker_09.rs:1564-1788`, CommonJS, JSDoc reparsed into type nodes flagged `NodeFlags::Reparsed`,
   with `get_type_at_location` going through `get_reparsed_node_for_node`). Unannotated parameters
   are `any`. TS does no interprocedural parameter inference.

### 1.8 Integration design for tsllvm (verdict: **adopt as an optional, out-of-band hint oracle**)

Principles (non-negotiable for tsllvm):
- TS types are **speculation inputs only**. Every hint yields a guarded fast path plus a generic
  path in the same function, with no interpreter and no deopt-to-VM. This matches Bun AOT's rule,
  stated in code-adjacent docs: "A TypeScript type is a speculation. It never removes a check."
  (oven-sh/WebKit `Source/JavaScriptCore/aot/README.md`, `c05955e3`).
- `any`/`unknown`/type-parameter/error types mean **no hint**. Number never implies int32. Integer
  facts come from tsllvm's own range analysis, with `number` only *suggesting* that it is worth
  running.
- A failed oxc↔tsrs span join means no hint (always safe).

Architecture:
1. New crate `crates/tsllvm_tshints` behind a cargo feature `ts-hints` (default on). Pin tsrs exactly
   (`tsrs_compiler = "=7.1.0-beta.tsrs6"` …), because API churn is weekly (§1.4).
2. **Run tsrs out-of-process (or at least before MLIR is created) and emit a hint table, not live
   handles.** Reasons from code: process-global leak arena plus a fixed-address 32 GiB reservation
   (§1.2, #1134); `&mut Checker` and per-checker type identity; `'static` everything. A child
   process `tsllvm-tshints` (same binary, subcommand) writes `Vec<(FileId, span_start, span_end, Hint)>`.
   The compiler reads it and then forgets tsrs exists. That isolates crashes and panics too, since
   tsrs panics are still being fixed weekly, e.g. #1137 and #1096 in the last 3 days. In-process is
   acceptable later behind `plain-ptrs` if profiling says the IPC matters (it won't).
3. Hint lattice (serialised, compiler-independent):
   `Hint = Num | Str | Bool | BigInt | Nullish | Fn{arity, ret: Box<Hint>} | Obj{shape: Vec<Atom>, proto: Option<ClassId>} | Arr(Box<Hint>) | Tuple(Vec<Hint>) | Union(SmallVec<Hint;4>) | Class(ClassId)`.
   Map from `TypeFlags`: `NumberLike` without `Enum` maps to `Num`. Literal types widen via
   `get_base_type_of_literal_type_exported`. A `Union` with more than 4 members, or one
   containing `Any`/`Unknown`, is dropped.
4. Consumers in the `dyn` dialect:
   - `Num` on a loop variable or arithmetic seeds **speculative unboxed f64** SSA with a
     `dyn.guard_kind` at entry and loop-versioning (Bun-style diamond), and seeds int32 range analysis.
   - `Obj{shape}` and class declarations seed **initial hidden-class / transition-chain
     prediction and preallocated inline slots**, keeping the shape check on every access.
   - `Fn` on a call target ranks devirtualisation candidates only. The callee identity is still
     proven by tsllvm's own whole-program call graph.
   - `Union` of discriminated literals: pre-build switch dispatch.
5. Plain JS: run with `allowJs: true, checkJs: false, noEmit: true`. Expected yield is small
   (literals, local returns, `this.x=` expandos). tsllvm's own whole-program inference must carry
   untyped code. Measure the hint hit rate per corpus before investing.
6. Determinism: one checker, `single_threaded = True`, canonical diagnostics. The hint table is
   part of the build-cache key.
7. Conformance guard: CI runs every tsllvm test in **three modes**: hints on, hints off, and
   **hints adversarially inverted**. All must produce identical output, the same discipline as
   Bun's "speculations that fail on purpose" lane (WebKit `aot/README.md`).

Minimal Rust sketch against the real API at `312ffc53`. It was written against the signatures
above but **not compiled**. Names marked `/*?*/` need a check against the pinned version.

```rust
use std::sync::Arc;
use tsrs_compiler::{new_compiler_host, new_program, Context, ProgramOptions};
use tsrs_core::{CompilerOptions, P, Tristate};
use tsrs_checker::{Checker, Type, TypeFlags, is_type_any};
use tsrs_vfs::{FS, bundled::embed as bundled};
use tsrs_ast::{Node, SourceFile};

pub struct MemFs { /* path -> text; impl tsrs_vfs::FS (vfs.rs:8): file_exists, read_file, directory_exists, ... */ }

pub fn hints_for(files: Vec<(String, String)>) -> Vec<(String, u32, u32, Hint)> {
    let fs: Arc<dyn FS> = Arc::new(bundled::wrap_fs(MemFs::new(&files)));
    let opts = CompilerOptions {
        allow_js: Tristate::True, /*?*/ no_emit: Tristate::True, /*?*/ checkers: Some(1),
        ..CompilerOptions::default()
    };
    let cmd = tsrs_tsoptions::new_parsed_command_line(
        P::new(opts), files.iter().map(|f| f.0.clone()).collect(), vec![], Default::default());
    let host = new_compiler_host("/", fs, &bundled::lib_path(), None, None, None);
    let mut po = ProgramOptions::new(P::new(cmd), host);
    po.single_threaded = Tristate::True;
    let program = new_program(po);            // &'static Program — leaks by design
    program.bind_source_files();
    let mut out = Vec::new();
    for (name, _) in &files {
        let sf: P<SourceFile> = program.get_source_file(name).unwrap();
        let mut c = program.get_type_checker_for_file(&Context::default(), sf);
        walk_exprs(sf, &mut |node: P<Node>| {          // via tsrs_ast visitor
            let start = tsrs_astnav::get_start_of_node(node, sf, false);
            let end = node.end().expect_source("source node"); /*?*/
            let t = c.get_type_at_location(node);
            if let Some(h) = to_hint(&mut c, t, 0) { out.push((name.clone(), start, end, h)); }
        });
    }
    out
}

fn to_hint(c: &mut Checker, t: P<Type>, depth: u8) -> Option<Hint> {
    if depth > 3 || is_type_any(Some(t)) { return None; }
    let f = t.flags.get();
    if f.intersects(TypeFlags::Any | TypeFlags::Unknown | TypeFlags::TypeParameter) { return None; }
    if f.intersects(TypeFlags::NumberLike) && !f.intersects(TypeFlags::Enum) { return Some(Hint::Num); }
    if f.intersects(TypeFlags::StringLike) { return Some(Hint::Str); }
    if f.intersects(TypeFlags::BooleanLike) { return Some(Hint::Bool); }
    if f.intersects(TypeFlags::Object) {
        if c.is_array_type_exported(t) { /* element via type arguments */ return Some(Hint::Arr(Box::new(Hint::Unknown))); }
        let a = c.get_apparent_type(t);
        let props = c.get_properties_of_type_exported(a);   // declaration order
        if props.len() <= 32 {
            return Some(Hint::Obj { shape: props.iter().map(|p| p.name().into() /*?*/).collect() });
        }
    }
    None
}
```

On the tsllvm side, join hints to oxc nodes by `(file, span.start, span.end)` in a `FxHashMap`
built once per file. Parenthesised expressions differ between parsers, so also try the inner
expression's span. Unmatched spans get no hint.

**Verdict.** tsrs is the best available source of TS 7 types in Rust, on the same toolchain. Its
conformance on `.types` baselines is gated in CI. The bun_sema port (below) is not published as a
library. It is **not** an oxc-semantic plugin, and its API is an unstable port surface with a
leak-arena memory model. Use it as an isolated, pinned, optional oracle that emits a span-keyed
hint table, and never as a dependency of tsllvm's IR or correctness. Re-evaluate in-process
embedding if tsrs ships the API asked for in #1117.

---

## 2. facebook/hermes `static_h` (Static Hermes)

- **Backend:** `shermes` lowers Hermes IR to **C** (`lib/BCGen/SH/SH.cpp`, 3,360 lines). It
  invokes the system C compiler (`tools/shermes/compile.cpp:121-370`, "Configuration for invoking
  the C compiler") and links `-lhermesvm` / `-lhermesvmlean` (`_a` for static;
  `compile.cpp:333-339`, `5f7a6eb`). It does not use LLVM directly. Untyped code compiles to C
  calls into the VM runtime with emitted property caches (`ReadPropertyCache`/`WritePropertyCache`
  in `SH.cpp:3207-3302`).
- **The VM is always linked**, and it still contains an interpreter and a JIT (`lib/VM/JIT/{arm64,x86-64}`).
- **eval:** a runtime `eval` compiles source to Hermes bytecode in-process
  (`lib/VM/JSLib/eval.cpp:38-105`, `hbc::compileEvalModule` / `createBCProviderFromSrc`), then the
  VM runs it. That is an interpreter fallback. Direct eval **cannot see locals**: the compiler warns
  "Direct call to eval(), but lexical scope is not supported" (`lib/Sema/SemanticResolver.cpp:1149`).
  `with` is a **compile error** (`SemanticResolver.cpp:759`). Whether lean builds reject eval is **UNVERIFIED**.
- **Typed mode** (`-typed`, `tools/shermes/shermes.cpp:356`; forces strict mode at `:657-662`;
  Flow syntax, with TS only via `-parse-ts` conversion): its checker is `lib/Sema/FlowChecker*.cpp`.
  Implicit `any`→T conversions become `CheckedTypeCastInst` (`include/hermes/IR/Instrs.h:6329`,
  emitted in `lib/IRGen/ESTreeIRGen-expr.cpp:56,247-259,1538`). So typed mode is **sound by runtime
  checks**, not by trust. Unannotated functions are "untyped" and their calls are not checked, and
  typed arrays and exact object literals are frozen to untyped code (`doc/TypedLanguage.md:63-141`).
  The doc's first line reads "in progress and considered unstable" (`e5c781e6`, 2026-11-18).
- **GC:** Hades by default (`CMakeLists.txt:122`). `HERMESVM_BOXED_DOUBLES` and
  `HERMESVM_COMPRESSED_POINTERS` are build options (`CMakeLists.txt:438-459`). The exact
  HermesValue encoding was not re-read in this pass (**UNVERIFIED**).
- **Deliberate spec deviations** (in-repo `doc/Features.md`, `doc/SpecIncompat.md`, `5f7a6eb`):
  local eval, `with`, ESM loader, `Symbol.species`, `Symbol.unscopables`, sloppy `arguments`
  mapping, and **TDZ checks off by default** (`-Xenable-tdz`).
- **test262:** no pass rate in the repo. The skiplist has 1,673 `skip_list` and 430
  `permanent_skip_list` entries, plus unsupported features such as `Symbol.species`,
  `tail-call-optimization`, `Temporal`, `regexp-v-flag` and `explicit-resource-management`
  (`utils/testsuite/skiplist.json`). The runner has a `--shermes` mode (`utils/testsuite/cli.py:125`).

## 3. CanadaHonk/porffor

- **Targets:** `Prefs.target ?? 'c'` and `'native'`, which drives clang/cc/tcc/zig
  (`compiler/index.js:77-151`). **There is no Wasm backend at HEAD**: zero `wasm` mentions in
  `compiler/{index,codegen,render}.js`. The C is rendered by `compiler/render.js` (5,997 lines).
- **Value repr:** `jsval` is a **NaN-boxed u64** (`compiler/ir.js:18`) with type tags in
  `compiler/types.js`. Strings come in two kinds: `ByteString` (latin1) and `String`.
- **GC/memory:** generational GC with a 1 MiB nursery (`render.js:2296`), mark and young bits plus
  **card marking** (`:2338-2341`, `porf_gc_card`), and **conservative scanning of the C stack**
  ("false conservative roots", `:2434`; `porf_c_stack_top` at `:2050`). It runs over 32-bit
  offsets into one reserved mmap arena (`:2191-2204`). The rework landed in `5a594e1`
  (2026-11-04, "object model and gc: shapes, inline caches, generational gc rework").
- **eval:** a string that is known at compile time is parsed and inlined by `parseEval`
  (`compiler/semantic.js:330-365`, `compiler/codegen.js:2248-2266`). The same goes for `new Function`
  with known strings (`codegen.js:2269+`). For anything else, `eval`/`Function` **throw
  `SyntaxError('Dynamic code evaluation is not supported')`** (`compiler/builtins/function.ts:5-11`).
- **test262 (own CI data file):** `test262/history.json` (newest first) records **96.23%:
  51,389 / 53,404** at `1440e00a` (2026-11-05), against 4,496 passes in 2023-07. The runner scans
  all of `test/` (`test262/read.js`), one run per file, honouring `onlyStrict`. Caveat: much of
  test262's eval coverage uses literal strings, which porffor constant-folds. The percentage
  therefore overstates support for real dynamic code.

## 4. PerryTS/perry

- **eval ("linked interpreter") is real code:** `crates/perry-runtime/src/dyn_eval/` (#6559). It
  is a **tree-walking interpreter over the SWC AST**, using the compiler's own parser
  (`dyn_eval/mod.rs:1-49`), and it covers "the pragmatic subset" that ajv, fast-json-stringify,
  find-my-way and zod generate (`dyn_eval/interp.rs:1-10`). Constructs outside that subset throw a
  diagnostic TypeError. Class expressions get a deliberately narrow subset (#10661). It is gated by
  the cargo feature `dyn-eval`, which is on by default (`crates/perry-runtime/Cargo.toml:79,280-290`).
  The auto-optimize path re-adds features per program, and a program "that links no dyn-eval
  interpreter" makes `new Function` throw (`changelog.d/wpfacts-function-ctor-without-interpreter.md`).
- **Prototype freezing is verified:** `crates/perry-runtime/src/object/builtin_proto.rs:1009-1038`
  throws "Cannot replace/delete/redefine built-in member …: built-in objects are read-only in a
  compiled program" (DEC 250). The runtime also keeps a set-only "pristine" shadow bit per intrinsic
  prototype (`builtin_proto.rs:1-30`) that emitted code folds into branches.
- **GC:** `gc/mod.rs:1-23` describes mark-sweep with an 8-byte header and arena-walked objects,
  "precise thread-local roots + optional conservative stack scan", and debt-paced incremental work.
  The same directory contains a young generation, nursery, copying collector, remembered set and
  write barriers (`gc/copying*.rs`, `gc/barrier/*`). It is a hybrid generational design.
- `__proto__` assignment storing a literal property is still a listed gap
  (`docs/src/language/limitations.md:143-148`).

## 5. vercel-labs/scriptc (v0.4.17)

- **QuickJS is still in the tree** (`packages/runtime/vendor/quickjs-ng/`). It is used (a) by the
  build-time `comptime` evaluator, a separate process (`native/llvm-codegen/comptime/build.mjs:12-31`
  compiles `quickjs.c`), and (b) as `libregexp`/`libunicode` linked into programs
  (`packages/runtime-pack-common/scripts/build.mjs:133,669-679`). `quickjs.c` is not linked into the
  runtime pack. The embedded quickjs `--dynamic` tier was removed (`CHANGELOG.md:1261`).
- **New since the earlier pass: "Node islands" embed real Node.js/V8 in-process.**
  **PR #1685** (merged 2026-10-27, `dfb7afcd`) added "Load Node.js in-process on first use: libnode
  bridge and runtime loader". The runtime `dlopen`s a libnode pack (`packages/runtime/src/scr_node_island*.c`).
  Packages that cannot compile, for example ones that use `node:vm`, are sloppy-mode, or patch
  builtins (PR #2591), run inside that embedded Node. Follow-ups include #1696 (event loop on
  Node's libuv), #1898 (bounding V8's stack scan), #3307 and the open #3240/#3131. The doc page
  `docs/content/limitations/runtime-code-evaluation.mdx` still says "A compiled program embeds no
  JavaScript engine". Open PR **#3131** exists to "correct the pages that deny them". In native code,
  `eval`/`new Function` throw `EvalError` (that same doc). It is **UNVERIFIED** whether code in an
  island can eval freely, though it is real V8.
- **RC + cycle collector:** `packages/runtime/src/scr_cycle.c` (2,714 lines) implements a
  **generational, synchronous Bacon–Rajan trial-deletion** collector (markGray/scan/gather) over
  "cycle-headered objects only". It has nursery, mature and old generations, "in the shape CPython
  uses", to avoid quadratic rescans (`scr_cycle.c:1-60`). Retain/release lives in `scr_rc.h`.
  Compile-time cycle analysis is in `packages/compiler/src/backend/cycle-analysis.ts`.
- **Strings:** stored as **WTF-8** with UTF-16 semantics for length, indices and comparison
  (`docs/content/limitations/strings-and-sorting.mdx`; `scr_wtf8_*` in `packages/runtime/src/scr_string.c:591-830`).
  This is not the plain UTF-8 deviation the earlier doc described.
- **test262:** the in-repo runner (`tests/test262/`) pins `7ab7fafa` but vendors only **208**
  test files, and `expectations.json` is `{}`. **No pass rate is published in the repo.**
  `tests/test262/README.md` still says "The default backend may fall back from LLVM to C", which
  is stale relative to the LLVM-only backend.
- It depends on `typescript` `7.1.0-beta` (`packages/compiler/package.json:44`). How it calls the
  checker is **UNVERIFIED**.

## 6. oven-sh/bun — AOT

- **The code is real and merged:** **PR #45631** "Compile TypeScript to machine code ahead of time:
  `bun build --compile --aot`", by Jarred-Sumner, merged 2026-10-27 as `8d5672c5`: **+2,321,195 /
  −25,784 lines, 18,974 files**. About 148 merged PRs mention aot, and robobun/claude branches
  carry many follow-ups (#49700, #49698, #49640, …).
- **Front end (Rust, in oven-sh/bun):** `src/aot` (crate `bun_aot`, 665 files) does load,
  lower, link, emit and report. It emits the program as **bytes in a wire format**
  (`src/aot/emit/mod.rs` `ProgramBytes`). **`src/sema` is Bun's own Rust TypeScript checker, "Large
  parts of `check` and `bind` are ported from typescript-go"** (`src/sema/lib.rs:1-5`). Bun did not use tsrs.
- **Engine (C++, oven-sh/WebKit `Source/JavaScriptCore/aot/`, README at `c05955e3`):** the
  pipeline is Scan → Link (whole-program facts) → Plan (object layouts, calling conventions) →
  Walk (optimise per function) → Emit. "JavaScript does not go through B3 or Air: `machine/` is
  the back end". Values keep JSC's runtime. "A TypeScript type is a speculation. It never removes
  a check". There is no profile and no build-time execution. The bridge is
  `src/jsc/bindings/BunAOTCompile.cpp`, with a schema-hash `static_assert` between the Rust and C++ halves.
- **eval:** interpreted at runtime. Strings the build can constant-evaluate are compiled and used
  when the runtime string matches (`docs/compiler/compatibility.mdx:77-104`). The engine has
  `aot/runtime/AOTInterpreterSlowPaths.cpp` and `AOTDirectEvalOperations.cpp`. That it is LLInt
  specifically is **UNVERIFIED**.
- **Testing discipline:** every whole program runs four ways ("as written, with its types erased,
  with speculations that fail on purpose, and with proof checks. Every run must print the same.")
  (WebKit `aot/README.md`).
- **Release status:** stable `bun-v1.4.5` (2026-11-19) does **not** contain the merge commit.
  `gh api compare bun-v1.4.5...8d5672c5` reports diverged, with 26 commits ahead. AOT is on
  main/canary only.

## 7. manuel-serrano/hop (hopc)

- **Property caches:** the `js2scheme/propcache.scm` stage "Add a cache to each object property
  lookup". The runtime `JsPropertyCache` (`hopscript/types.scm:159-196`) is a **multi-kind inline
  cache**: `imap` (inlined props), `emap` (extended), `cmap` (own), `pmap` (prototype), `nmap`,
  `amap` (accessor), `xmap`, each with its own index, plus an `owner` and miss/hit counters. Caches
  are a static C array `__bgl_pcache[]` (`hopscript/property_expd.sch:159-206`) with per-`cmap`
  **vtables** (`hopscript/property.scm:335-393`, thresholds 200/300). Optional **binary code
  patching** of cache hits applies under `HOP_REWRITE_OPCODE` (`hopscript/bglhopscript_rewrite.h`).
- **eval:** `%js-direct-eval` → `%js-eval` (`hopscript/public.scm:3135-3279`). It runs the **full
  js2scheme compiler at runtime** (`j2s-compile … :driver (j2s-eval-driver)`, `js2scheme/compile.scm:316`)
  and then Bigloo's `eval` on the generated Scheme. So hopc links a compiler **and** the Bigloo
  evaluator (an interpreter) into every program. JSON-looking strings take a parser fast path.
- **GC:** links `bigloogc` (`configure:802`). Its exact collector is **UNVERIFIED** (Boehm-derived per Bigloo lore).

---

## Corrections to 03-projects-landscape.md

1. **scriptc "no embedded engine / QuickJS fully gone?: UNVERIFIED".** Wrong and stale both ways.
   quickjs-ng is still vendored and used, for comptime (out of process) and for regex/Unicode
   libraries. More importantly, since 2026-10-27 scriptc **embeds Node.js/V8 in-process** for
   "Node islands" (PR #1685, `scr_node_island*.c`). scriptc is now the opposite of interpreter-free
   for any program with an island.
2. **scriptc version and strings.** The current version is 0.4.17, not 0.2.x. Strings are
   **WTF-8 with UTF-16 semantics**, not a UTF-8 semantic deviation. The cycle collector is
   generational Bacon–Rajan (`scr_cycle.c`).
3. **Bun AOT "compiler source in oven-sh/bun?".** Yes, the front end is there (Rust `src/aot` plus
   its own tsgo-port checker `src/sema`). The machine-code backend is in oven-sh/WebKit
   `JavaScriptCore/aot/machine`. It merged in PR #45631 on 2026-10-27. **It is not in any stable
   release** (v1.4.5 lacks it). The canary-only claim stands. The "LLInt for eval" claim is
   **UNVERIFIED**: the code shows an AOT interpreter slow path, not necessarily LLInt.
4. **Static Hermes "native (C/LLVM: UNVERIFIED)".** It is **C** via the system C compiler, linking
   the full Hermes VM (interpreter plus JIT). Eval compiles to bytecode at runtime. `with` is a
   compile-time error. TDZ is off by default, a deviation the earlier doc missed.
5. **Porffor.** "C / Wasm" → **C/native only** at HEAD. "No eval" → **compile-time-known eval and
   Function strings are compiled**, other strings throw SyntaxError. "~50–55% test262" → **96.23%
   (51,389/53,404) on 2026-11-05** from its own `history.json`, with the constant-eval caveat.
   Value repr "UNVERIFIED" → NaN-boxed u64. GC "historically none" → generational with conservative
   stack scanning and card marking (Nov 2026).
6. **Perry "generational GC".** It is a hybrid: mark-sweep, precise plus optional conservative
   roots, a nursery/copying young generation and barriers. The "linked interpreter" is a
   **subset** tree-walker over the SWC AST (#6559) that can be compiled out (`dyn-eval` feature).
7. **Hop "eval via linking an interpreter: UNVERIFIED".** Verified, and it is stronger: it links
   the **whole JS→Scheme compiler plus Bigloo's evaluator**.
8. **TS 7 section ("no programmatic API until 7.1; use a Go/IPC bridge or own checker").** Stale.
   **tsrs** (Rust port of tsgo, crates on crates.io, same Rust toolchain as tsllvm) and **bun_sema**
   (Bun's private port) both exist. tsrs is the practical option for tsllvm (§1.8).
9. The earlier doc implied a "convergence on RC + cycle collector" (scriptc) versus "generational
   tracing" (Perry). Updated picture from code: Porffor and Perry both now use **conservative
   stack scanning**. scriptc's RC has to be backed by a generational cycle collector to avoid
   quadratic behaviour (`scr_cycle.c` comments on splay trees).

## Implications for tsllvm

1. **Adopt tsrs, but as an isolated, pinned hint oracle that emits a span-keyed table** (§1.8).
   Do not let `P<T>`, `&'static Program` or the 32 GiB fixed reservation into tsllvm's address
   space initially. Budget for a weekly version bump, or pin and lag on purpose.
2. **Expect little from TS types on untyped JS.** TS gives `any` to every unannotated parameter.
   tsllvm needs its own whole-program link/fixpoint (Bun's Link stage is the model). TS hints are a
   seed and a tie-breaker, not the engine.
3. **Copy Bun's test discipline verbatim:** run every test with types as written, types erased,
   speculations forced to fail, and proof checks, and require byte-identical output. This is the
   only way to prove "types are hints, never truth" in practice.
4. **Nobody has shipped interpreter-free runtime eval.** In the code: Hermes compiles to bytecode
   and runs its VM. Bun interprets. Perry runs a subset tree-walker. Hop links compiler plus
   evaluator. scriptc throws, or runs the code in embedded V8. Porffor throws. tsllvm's
   "compile at runtime through the same MLIR pipeline (JIT), never interpret" is unoccupied
   territory. The closest analogue is Hop, which runs its *own compiler* at runtime, and tsllvm
   should study `j2s-eval-driver` as the pass subset an eval compile actually needs.
5. **Constant-string eval folding is mandatory and cheap.** Porffor, Bun and Perry all do it. Do
   not report test262 percentages without separating literal-eval tests from dynamic ones,
   otherwise the number is inflated as Porffor's is.
6. **Spec deviations everyone else takes: freezing built-in prototypes (Perry DEC 250, Bun), TDZ
   off (Hermes), no local eval (Hermes).** tsllvm should instead use Perry's *pristine-bit* idea
   (`builtin_proto.rs`): one set-only bit per intrinsic prototype, checked in the fast path. That
   keeps spec semantics, because mutation flips the bit and drops to the generic path, while
   still getting most of the benefit.
7. **GC:** two independent 2026 AOT JS compilers (Porffor, Perry) converged on **generational
   collection with conservative stack scanning**. That combination works with LLVM without stack
   maps. If tsllvm aims for RC, scriptc's code shows the cost: a 2.7 kLoC generational cycle
   collector plus compile-time cycle analysis.
8. **Hidden-class inline caches à la Hop are proven for AOT JS.** The multi-kind `JsPropertyCache`
   (own/proto/accessor/extended) with per-map vtables is the concrete layout to start from in the
   `dyn` dialect's property-access lowering.
