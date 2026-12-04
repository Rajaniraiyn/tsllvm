#!/usr/bin/env node
// Measure startup-inclusive wall time in fresh processes, one at a time.
// usage: node scripts/bench.ts [--runs N] [--rounds N] [--filter GLOB] [--tsllvm PATH] [--cc PATH] [--baseline-pipeline PIPELINE]
// TSLLVM_BENCH_GATE=report prints the typed timing gate without failing on it.

import { createHash } from "node:crypto";
import { copyFileSync, existsSync, globSync, mkdirSync, mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import { stripTypeScriptTypes } from "node:module";
import { arch, cpus, platform, release, tmpdir } from "node:os";
import { basename, join, matchesGlob, resolve } from "node:path";
import { parseArgs } from "node:util";
import { type Comparison, comparePaired, identical, roundOrder } from "./bench-gate.ts";
import { fetchSource } from "./corpus-fetch.ts";
import { programs } from "./corpus-manifest.ts";
import { stage } from "./corpus.ts";
import { nodeEnv as env } from "./differential.ts";
import { ROOT, run } from "./lib.ts";
import { checkTypedWorkloads, typedWorkloads } from "./typed-bench.ts";

const { values: opts } = parseArgs({
  options: {
    runs: { type: "string", default: "11" },
    // Alternating rounds of erased, annotated and wrong-hint runs for the typed gate.
    rounds: { type: "string", default: "30" },
    filter: { type: "string", default: "*.{js,ts}" },
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    cc: { type: "string", default: process.env.CC || "cc" },
    "baseline-pipeline": { type: "string" },
  },
});
const runs = Number(opts.runs);
if (!Number.isSafeInteger(runs) || runs < 1) throw new Error("--runs must be a positive integer");
const rounds = Number(opts.rounds);
if (!Number.isSafeInteger(rounds) || rounds < 2) throw new Error("--rounds must be an integer of at least 2");
const gateMode = process.env.TSLLVM_BENCH_GATE || "enforce";
if (gateMode !== "enforce" && gateMode !== "report") throw new Error("TSLLVM_BENCH_GATE must be enforce or report");
const compiler = resolve(opts.tsllvm!);
const files = globSync(`bench/${opts.filter}`, { cwd: ROOT }).sort();
const octaneEntrypoints = new Map([
  ["octane-richards", "runRichards"],
  ["octane-deltablue", "deltaBlue"],
]);
const octane = programs.filter(({ id, entry }) =>
  octaneEntrypoints.has(id) && matchesGlob(entry, opts.filter!));
if (!files.length && !octane.length) throw new Error("no matching benchmarks");

const encodings = ["nanbox", "jsc"] as const;
const hintModes = ["nanbox+hints", "jsc+hints"] as const;
const wrongHintModes = ["nanbox+wrong-hints", "jsc+wrong-hints"] as const;
const baseModes = [...encodings, "node", "node --jitless"] as const;
const predictionOffModes = ["nanbox+layout-off", "jsc+layout-off"] as const;
const collectionLinearOffModes = ["nanbox+collection-linear-off", "jsc+collection-linear-off"] as const;
const byteSearchOffModes = ["nanbox+byte-search-off", "jsc+byte-search-off"] as const;
const projectionOffModes = ["nanbox+projection-off", "jsc+projection-off"] as const;
const scalarDecimalModes = ["nanbox+decimal-scalar", "jsc+decimal-scalar"] as const;
const baselineModes = ["nanbox+baseline", "jsc+baseline"] as const;
const comparisonModes = ["nanbox+comparison", "jsc+comparison"] as const;
// Native stack checks off (#976), paired against the default build.
const stackOffModes = ["nanbox+stack-off", "jsc+stack-off"] as const;
const stackCheckWorkloads = new Set(["fib", "hot-closure", "class-layout", "octane-richards", "octane-deltablue"]);
const baselinePipeline = opts["baseline-pipeline"] || undefined;
type NativeMode = (typeof encodings | typeof hintModes | typeof wrongHintModes | typeof projectionOffModes | typeof scalarDecimalModes | typeof baselineModes | typeof comparisonModes | typeof stackOffModes)[number];
type Mode = NativeMode | (typeof baseModes | typeof predictionOffModes | typeof collectionLinearOffModes | typeof byteSearchOffModes)[number] | "c";

async function measure(command: string[], timeoutMs: number, hints = "off", options?: NodeJS.ProcessEnv) {
  const runtime = { ...env, TSLLVM_HINTS: hints, ...options };
  const start = performance.now();
  const result = await run(command, { timeoutMs, env: runtime });
  const ms = performance.now() - start;
  if (result.timedOut || result.code !== 0)
    throw new Error(`${command.join(" ")}: ${result.timedOut ? "timed out" : `exit status ${result.code}`}\n${result.stderr}`);
  return { ms, stdout: result.stdout, stderr: result.stderr };
}

function stats(samplesMs: number[]) {
  const sorted = samplesMs.toSorted((a, b) => a - b);
  const mid = Math.floor(sorted.length / 2);
  const medianMs = sorted.length % 2 ? sorted[mid]! : (sorted[mid - 1]! + sorted[mid]!) / 2;
  const mean = samplesMs.reduce((sum, ms) => sum + ms, 0) / samplesMs.length;
  const stddevMs = Math.sqrt(samplesMs.reduce((sum, ms) => sum + (ms - mean) ** 2, 0) / samplesMs.length);
  const p95Ms = sorted[Math.ceil(sorted.length * 0.95) - 1]!;
  return { medianMs, minMs: sorted[0]!, p95Ms, stddevMs, samplesMs };
}

const work = mkdtempSync(join(tmpdir(), "tsllvm-bench-"));
async function qualifyMlirPasses(source: string, expected: Buffer) {
  const prefix = "canonicalize,tsllvm-split-suspensions,tsllvm-localize-entry-slots";
  const promote = `${prefix},mem2reg,canonicalize`;
  const configurations = [
    { name: "baseline", passes: promote },
    { name: "mem2reg off", passes: `${prefix},canonicalize` },
    { name: "SROA", passes: `${prefix},sroa,mem2reg,canonicalize` },
    { name: "inline", passes: `${promote},inline` },
    { name: "SCCP", passes: `${promote},sccp` },
    { name: "checked multiply", passes: promote, lowering: "{int32-loop-multiply=true}" },
  ];
  const builds = [];
  for (const encoding of encodings) {
    for (const { name, passes, lowering = "" } of configurations) {
      const pipeline = `builtin.module(${passes},cse,tsllvm-lower-to-llvm${lowering})`;
      const command = [compiler, "build", source, "-O2", "-C", `value-encoding=${encoding}`,
        "-C", "keep-builtins=all", "--pipeline", pipeline];
      const { stdout: ir } = await measure([...command, "--emit=mlir-llvm", "-o", "-"], 30_000, "ast");
      const text = ir.toString();
      const allocas = [...text.matchAll(/\bllvm\.alloca\b/g)].length;
      const calls = [...text.matchAll(/\bllvm\.call @/g)].length;
      const checkedProducts = [...text.matchAll(/\bllvm\.intr\.smul\.with\.overflow\b/g)].length;
      if (name === "checked multiply" && !checkedProducts)
        throw new Error(`${source}: expected checked signed multiply in the LLVM dialect`);

      const executable = join(work, "mlir-passes.out");
      const { ms: compileMs } = await measure([...command, "-o", executable], 180_000, "ast");
      const { stdout } = await measure([executable], 30_000);
      if (!stdout.equals(expected))
        throw new Error(`${source} (${encoding}, ${name}): checksum differs from Node`);
      builds.push({ encoding, name, pipeline, irBytes: ir.byteLength, allocas, calls,
        checkedProducts, compileMs, binaryBytes: statSync(executable).size });
    }
  }
  return builds;
}

// Principle 6 bounds for each typed workload and encoding, against the erased
// build. Timing bounds apply to the paired ratio's 95% interval (bench-gate.ts).
const gate = {
  annotatedSlowdown: 0.02,
  // Wrong hints, and annotations under forced misses (initial bound from #872).
  wrongSlowdown: 0.06,
  // Annotated executable bytes over erased bytes.
  annotatedGrowth: 0.01,
};
// Measured costs beyond a bound, each tracked by an open issue. The row is
// judged against this bound instead, and the summary names the issue.
const trackedCosts = [
  // Correct slot hints cost +1.7% to +2.2% on Intel and +2.1% to +4.1% on AMD
  // EPYC in 20 runs; lying hints cost nothing (research/measurements.md).
  { workload: "octane-richards", encoding: "nanbox", build: "annotated", bound: 0.05, issue: 1010 },
];

// `typed` is an annotated TypeScript copy of `file` that strips to the same program.
async function benchmark(file: string, index: number, typed?: string) {
  const annotationHints = basename(file) === "annotated-arithmetic.ts";
  const original = resolve(ROOT, file);
  const source = annotationHints ? join(work, basename(file)) : original;
  if (annotationHints) copyFileSync(original, source);
  const node = [process.execPath, source];
  const { stdout: expected } = await measure(node, 30_000);
  if (!expected.length) throw new Error(`${file}: Node produced no checksum`);
  let nodeSource = source;
  if (file.endsWith(".ts")) {
    // Node's TypeScript loader needs WebAssembly, which --jitless disables.
    // Time the same stripped workload in both Node modes, outside the loader.
    // Compile both variants as CommonJS from sibling files with equal-length
    // paths so module format and embedded paths do not skew this comparison.
    nodeSource = join(work, annotationHints ? "annotated-arithmetic.js" : "node-benchmark.mjs");
    writeFileSync(nodeSource, stripTypeScriptTypes(readFileSync(source, "utf8")));
  }

  const layout = basename(file) === "class-layout.js";
  const smallCollections = basename(file) === "small-collections.js";
  const byteSearch = basename(file) === "typed-array-byte-search.js";
  const runtimeModes = smallCollections ? collectionLinearOffModes : byteSearch ? byteSearchOffModes : [];
  const projection = basename(file).startsWith("integrity-");
  const cSource = source.replace(/\.[jt]s$/, ".c");
  const modes: Mode[] = [...baseModes];
  const nativeModes: NativeMode[] = [...encodings];
  const checkerHints = basename(file) === "hinted-subtraction.js";
  if (checkerHints || annotationHints || typed) {
    modes.push(...hintModes);
    nativeModes.push(...hintModes);
  }
  if (annotationHints || typed) {
    modes.push(...wrongHintModes);
    nativeModes.push(...wrongHintModes);
  }
  const forcedMissModes: NativeMode[] = [];
  if (annotationHints) {
    forcedMissModes.push(...encodings, ...hintModes, ...wrongHintModes);
    const miss = await measure([process.execPath, nodeSource, "--force-miss"], 30_000);
    if (!miss.stdout.equals(expected))
      throw new Error(`${file}: guard-hit and guard-miss workloads produced different Node checksums`);
  }
  if (layout) modes.push(...predictionOffModes);
  modes.push(...runtimeModes);
  if (projection) {
    modes.push(...projectionOffModes);
    nativeModes.push(...projectionOffModes);
    const { stdout: mlir } = await measure(
      [compiler, "build", source, "--emit=mlir-llvm", "-o", "-"], 30_000,
    );
    if (!mlir.includes("llvm.call @tsllvm_rt_stable_own_data"))
      throw new Error(`${file}: expected a stable own-data proof in the benchmark`);
  }
  if (basename(file) === "decimal-parser.js") {
    modes.push(...scalarDecimalModes);
    nativeModes.push(...scalarDecimalModes);
  }
  const stackChecks = stackCheckWorkloads.has(basename(file, ".js"));
  if (stackChecks) nativeModes.push(...stackOffModes);
  if (existsSync(cSource)) modes.push("c");
  if (baselinePipeline) {
    modes.push(...baselineModes, ...comparisonModes);
    nativeModes.push(...baselineModes, ...comparisonModes);
  }
  const builds = [];
  const commands = new Map<Mode, string[]>([
    ["node", [process.execPath, nodeSource]],
    ["node --jitless", [process.execPath, "--jitless", nodeSource]],
  ]);

  // Alternate build order across workloads to balance startup and cache effects.
  for (const mode of index % 2 ? nativeModes.toReversed() : nativeModes) {
    const encoding = mode.startsWith("nanbox") ? "nanbox" : "jsc";
    const hints = mode.endsWith("+wrong-hints") ? "lie"
      : mode.endsWith("+hints") ? (annotationHints ? "ast" : "on") : "off";
    const input = annotationHints && mode === encoding ? nodeSource
      : typed && hints !== "off" ? typed : source;
    const exe = join(work, `${mode}.out`);
    if (hints !== "off" && encoding === "nanbox") {
      const { stdout: dyn } = await measure([compiler, "build", input, "--emit=dyn", "-o", "-"], 30_000, hints);
      if (annotationHints && (!dyn.includes(".number(") || !dyn.includes(" = dyn.number_pair ")))
        throw new Error(`${file}: no guarded native Number entry`);
      if (checkerHints && !dyn.includes(" = dyn.number_sub "))
        throw new Error(`${file}: no guarded numeric subtraction; install the pinned tsrs package`);
    }
    const cmd = [compiler, "build", input, "-o", exe, "-O2", "-C", `value-encoding=${encoding}`];
    if (mode.endsWith("+projection-off")) cmd.push("-C", "stable-own-data=off");
    if (mode.endsWith("+decimal-scalar")) cmd.push("-Xllvm", "-tsllvm-decimal-parser=scalar");
    if (mode.endsWith("+stack-off")) cmd.push("-Xllvm", "-tsllvm-stack-guards=0");
    if (baselinePipeline && mode.endsWith("+baseline")) cmd.push("--pipeline", baselinePipeline);
    if (mode.endsWith("+baseline") || mode.endsWith("+comparison")) cmd.push("-C", "keep-builtins=all");
    const { ms: compileMs } = await measure(
      cmd,
      180_000,
      hints,
    );
    const sha256 = createHash("sha256").update(readFileSync(exe)).digest("hex");
    builds.push({ mode, encoding, hints, compileMs, binaryBytes: statSync(exe).size, sha256 });
    commands.set(mode, [exe]);
  }

  if (modes.includes("c")) {
    const exe = join(work, "c.out");
    const { ms: compileMs } = await measure([opts.cc!, "-std=c11", "-O2", cSource, "-o", exe], 30_000);
    builds.push({ mode: "c", compileMs, binaryBytes: statSync(exe).size });
    commands.set("c", [exe]);
  }

  if (layout) {
    for (const [i, mode] of predictionOffModes.entries()) commands.set(mode, commands.get(encodings[i]!)!);
  }
  for (const mode of runtimeModes) {
    const encoding = mode.startsWith("nanbox") ? "nanbox" : "jsc";
    commands.set(mode, commands.get(encoding)!);
  }
  const samples = new Map(modes.map((mode) => [mode, [] as number[]]));
  const missSamples = new Map<Mode, number[]>(forcedMissModes.map((mode) => [mode, []]));
  function runtimeOptions(mode: Mode) {
    return {
      ...(layout && { TSLLVM_DISABLE_CLASS_LAYOUT_PREDICTION: mode.endsWith("+layout-off") ? "1" : undefined }),
      ...(smallCollections && { TSLLVM_DISABLE_SMALL_COLLECTION_LINEAR: mode.endsWith("+collection-linear-off") ? "1" : undefined }),
      ...(byteSearch && { TSLLVM_DISABLE_TYPED_ARRAY_BYTE_SEARCH: mode.endsWith("+byte-search-off") ? "1" : undefined }),
    };
  }
  async function checkedSample(mode: Mode, forceMiss = false) {
    const command = commands.get(mode)!;
    const { ms, stdout } = await measure(forceMiss ? [...command, "--force-miss"] : command, 30_000, "off", runtimeOptions(mode));
    if (!stdout.equals(expected)) {
      const input = forceMiss ? ", forced miss" : "";
      throw new Error(`${file} (${mode}${input}): expected ${JSON.stringify(expected.toString())}, got ${JSON.stringify(stdout.toString())}`);
    }
    return ms;
  }

  for (const mode of modes) await checkedSample(mode);
  for (const mode of forcedMissModes) await checkedSample(mode, true);
  for (let sample = 0; sample < runs; sample++) {
    // Rotate order to spread drift across engines. No timed processes overlap.
    for (let i = 0; i < modes.length; i++) {
      const mode = modes[(index + sample + i) % modes.length]!;
      samples.get(mode)!.push(await checkedSample(mode));
      const misses = missSamples.get(mode);
      if (misses) misses.push(await checkedSample(mode, true));
    }
  }
  // Principle 6 timing gate: erased, annotated and wrong-hint builds in
  // alternating rounds (E A W, W A E, ...), judged on per-round ratios.
  // A build byte-identical to the erased one is equal by definition.
  const gateComparisons = [];
  const gateInputs = annotationHints ? [false, true] : typed ? [false] : [];
  for (const forceMiss of gateInputs) {
    for (const [i, erased] of encodings.entries()) {
      const digest = (mode: NativeMode) => builds.find((build) => build.mode === mode)!.sha256;
      const tracked = (build: string) => trackedCosts.find((cost) => !forceMiss &&
        cost.workload === basename(file, ".js") && cost.encoding === erased && cost.build === build);
      const compared = [
        { mode: hintModes[i]!, bound: tracked("annotated")?.bound ?? (forceMiss ? gate.wrongSlowdown : gate.annotatedSlowdown) },
        { mode: wrongHintModes[i]!, bound: tracked("wrong")?.bound ?? gate.wrongSlowdown },
      ];
      const timed = compared.filter(({ mode }) => digest(mode) !== digest(erased)).map(({ mode }) => mode);
      const paired = new Map<NativeMode, number[]>([erased, ...timed].map((mode) => [mode, []]));
      if (timed.length) {
        for (let round = 0; round < rounds; round++) {
          for (const mode of roundOrder(round, [erased, ...timed])) paired.get(mode)!.push(await checkedSample(mode, forceMiss));
        }
      }
      const [annotated, wrong] = compared.map(({ mode, bound }): Comparison =>
        timed.includes(mode) ? comparePaired(paired.get(erased)!, paired.get(mode)!, bound) : identical(bound));
      gateComparisons.push({ input: forceMiss ? " (forced miss)" : "", encoding: erased, annotated: annotated!, wrong: wrong! });
    }
  }
  // Stack checks on against off, in alternating rounds like the gate. Bound 0:
  // the cost is invisible when the interval contains no slowdown.
  const stackComparisons = [];
  if (stackChecks) {
    for (const [i, on] of encodings.entries()) {
      const off = stackOffModes[i]!;
      const digest = (mode: NativeMode) => builds.find((build) => build.mode === mode)!.sha256;
      let comparison = identical(0);
      if (digest(on) !== digest(off)) {
        const paired = new Map<NativeMode, number[]>([[off, []], [on, []]]);
        for (let round = 0; round < rounds; round++) {
          for (const mode of roundOrder(round, [off, on])) paired.get(mode)!.push(await checkedSample(mode));
        }
        comparison = comparePaired(paired.get(off)!, paired.get(on)!, 0);
      }
      const bytes = (mode: NativeMode) => builds.find((build) => build.mode === mode)!.binaryBytes;
      stackComparisons.push({ encoding: on, comparison, onBytes: bytes(on), offBytes: bytes(off) });
    }
  }
  const comparisonMemory = [];
  if (runtimeModes.length && platform() === "linux") {
    for (const mode of [...encodings, ...runtimeModes]) {
      const { stdout, stderr } = await measure(
        ["time", "-f", "peak_rss_kib=%M", ...commands.get(mode)!], 30_000, "off", runtimeOptions(mode),
      );
      const rss = /^peak_rss_kib=(\d+)$/m.exec(stderr.toString());
      if (!rss || !stdout.equals(expected)) throw new Error(`${file} (${mode}): invalid memory sample`);
      comparisonMemory.push({ mode, rssKiB: Number(rss[1]) });
    }
  }
  return {
    name: basename(file, ".js"),
    typed: Boolean(typed || annotationHints),
    checksum: expected.toString(),
    builds,
    timings: modes.map((mode) => ({ mode, ...stats(samples.get(mode)!) })),
    comparisonMemory,
    forcedMissTimings: forcedMissModes.map((mode) => ({ mode, ...stats(missSamples.get(mode)!) })),
    gateComparisons,
    stackComparisons,
    mlirPasses: basename(file) === "mlir-passes.ts" ? await qualifyMlirPasses(source, expected) : [],
  };
}

const results = [];
const typedSources = new Map(typedWorkloads.flatMap(({ typed, javascript }) =>
  "bench" in javascript ? [[resolve(ROOT, javascript.bench), join(ROOT, typed)] as const] : []));
try {
  // Typed copies must stay the same program as the JavaScript they annotate.
  const typedFailures = await checkTypedWorkloads();
  if (typedFailures.length) throw new Error(typedFailures.join("\n"));
  if (octane.length) {
    const sources = await fetchSource("octane");
    // The drivers call the workloads directly. Keep their registration calls
    // valid without pulling Octane's own timing and scoring code into the build.
    sources.set("base.js", Buffer.from("function BenchmarkSuite() {}\nfunction Benchmark() {}\n"));
    for (const program of octane) {
      const directory = join(work, program.id);
      mkdirSync(directory);
      await stage(program, directory, sources);
      const file = join(directory, program.entry);
      // The corpus driver runs the first iteration and checks the result.
      // Repeat to match the 100-iteration workloads in the research survey.
      writeFileSync(file, `\nfor (let i = 1; i < 100; ++i) ${octaneEntrypoints.get(program.id)!}();\n`, { flag: "a" });
      files.push(file);
      // The typed entry swaps the pinned script for its annotated copy.
      const workload = typedWorkloads.find(({ name }) => name === program.id);
      if (workload && "octane" in workload.javascript) {
        const pinned = sources.get(workload.javascript.octane)!.toString();
        const entry = readFileSync(file, "utf8");
        if (entry.split(pinned).length !== 2) throw new Error(`${program.id}: pinned script not found once in the staged entry`);
        const typedFile = file.replace(/\.js$/, ".ts");
        writeFileSync(typedFile, entry.replace(pinned, () => readFileSync(join(ROOT, workload.typed), "utf8")));
        typedSources.set(file, typedFile);
      }
    }
  }
  for (const [index, file] of files.entries()) results.push(await benchmark(file, index, typedSources.get(resolve(ROOT, file))));
} finally {
  rmSync(work, { recursive: true, force: true });
}

const host = { platform: platform(), release: release(), arch: arch(), cpu: cpus()[0]?.model };
const cCompiler = results.some(({ timings }) => timings.some(({ mode }) => mode === "c"))
  ? (await measure([opts.cc!, "--version"], 10_000)).stdout.toString().split("\n")[0]
  : undefined;
// Each build's output already matched Node in checkedSample, so the gate
// checks the three performance bounds. With an input that forces every
// predicted guard to miss, the annotations are wrong too, so both hinted
// builds get the wrong-hint bound. Size is deterministic and always enforced;
// timing fails only when its whole 95% interval lies beyond the bound.
const gateRows = results.flatMap(({ name, gateComparisons, builds }) =>
  gateComparisons.map(({ input, encoding, annotated, wrong }) => {
    const bytes = (mode: NativeMode) => builds.find((build) => build.mode === mode)!.binaryBytes;
    const hinted = hintModes[encodings.indexOf(encoding)]!;
    const growth = bytes(hinted) / bytes(encoding) - 1;
    const beyond = (label: string, comparison: Comparison) => comparison.verdict === "fail"
      ? [`${label} ${formatComparison(comparison)} against erased, entirely beyond the ${pct(comparison.bound)} bound`] : [];
    const timingFailures = [...beyond("annotated", annotated), ...beyond("wrong hints", wrong)];
    const sizeFailures = !input && growth > gate.annotatedGrowth
      ? [`annotated executable ${pct(growth)} larger than erased (bound ${pct(gate.annotatedGrowth)})`] : [];
    return {
      name: name + input, encoding, annotated, wrong,
      erasedBytes: bytes(encoding), annotatedBytes: bytes(hinted), growth, timingFailures, sizeFailures,
    };
  }));
const rowFailures = (key: "timingFailures" | "sizeFailures") => gateRows.flatMap((row) =>
  row[key].map((failure) => `${row.name} (${row.encoding}): ${failure}`));
const timingFailures = rowFailures("timingFailures");
const sizeFailures = rowFailures("sizeFailures");
const gateFailures = [...sizeFailures, ...gateMode === "enforce" ? timingFailures : []];
const report = { runs, node: process.version, cCompiler, host, revision: process.env.GITHUB_SHA, optimization: "O2", baselinePipeline, results,
  gate: { bounds: gate, trackedCosts, rounds, mode: gateMode, rows: gateRows, timingFailures, sizeFailures, failures: gateFailures } };
const fmt = (ms: number) => ms.toFixed(2);
function pct(fraction: number) {
  return `${fraction >= 0 ? "+" : ""}${(fraction * 100).toFixed(1)}%`;
}
function formatComparison({ ratio, low, high, verdict }: Comparison) {
  return verdict === "identical" ? "identical binary" : `${pct(ratio - 1)} [${pct(low - 1)}, ${pct(high - 1)}]`;
}
const formatTiming = ({ medianMs, minMs, stddevMs }: ReturnType<typeof stats>) =>
  [medianMs, minMs, stddevMs].map(fmt).join(" / ");
const formatBuild = ({ compileMs, binaryBytes }: { compileMs: number; binaryBytes: number }) =>
  `${fmt(compileMs)} / ${binaryBytes}`;
const markdown = [
  `${runs} fresh processes per mode on ${host.platform}/${host.arch} (${host.cpu}), Node ${report.node}, tsllvm -O2.`,
  ...(cCompiler ? [`C references built at -O2 with ${cCompiler}.`] : []),
  "Run times are median / min / population standard deviation in ms and include startup. Builds are single samples.",
  ...(files.some((file) => file.endsWith(".ts")) ? ["Node timings for TypeScript workloads exclude type stripping."] : []),
  "",
  "| Benchmark | NaN-box (ms) | JSC (ms) | Node (ms) | Node jitless (ms) | C (ms) | NaN-box build (ms / bytes) | JSC build (ms / bytes) |",
  "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
  ...results.map(({ name, timings, builds }) => {
    const times = [...baseModes, "c"].map((mode) => {
      const timing = timings.find((sample) => sample.mode === mode);
      return timing ? formatTiming(timing) : "—";
    });
    const sizes = encodings.map((encoding) => formatBuild(builds.find((build) => build.mode === encoding)!));
    return `| ${[name, ...times, ...sizes].join(" | ")} |`;
  }),
  ...(baselinePipeline ? [
    "",
    `Baseline pipeline: \`${baselinePipeline}\``,
    "Both pipelines in this comparison keep all built-ins. The table above uses ordinary release pruning.",
    "",
    "| Benchmark | Encoding | Baseline (ms) | Default (ms) | Baseline build (ms / bytes) | Default build (ms / bytes) |",
    "| --- | --- | ---: | ---: | ---: | ---: |",
    ...results.flatMap(({ name, timings, builds }) => encodings.map((encoding, i) => {
      const baseline = baselineModes[i]!;
      const comparison = comparisonModes[i]!;
      const timing = (mode: NativeMode) => formatTiming(timings.find((sample) => sample.mode === mode)!);
      const build = (mode: NativeMode) => formatBuild(builds.find((sample) => sample.mode === mode)!);
      return `| ${[name, encoding, timing(baseline), timing(comparison), build(baseline), build(comparison)].join(" | ")} |`;
    })),
  ] : []),
  ...(gateRows.length ? [
    "",
    "TypeScript gate (principle 6): each typed workload is built from its erased JavaScript, its annotations (`TSLLVM_HINTS=on`, or `ast` for annotated-arithmetic) and lying hints (`TSLLVM_HINTS=lie`).",
    `The three builds run in ${rounds} alternating rounds (erased, annotated, wrong; then reversed) on this runner. Each cell is the median per-round ratio against erased with its bootstrap 95% interval.`,
    `A timing row fails only when the whole interval lies beyond its bound: annotated ${pct(gate.annotatedSlowdown)}; wrong hints, and annotations under a forced miss, ${pct(gate.wrongSlowdown)}. A build byte-identical to erased is not timed. Annotated may be at most ${pct(gate.annotatedGrowth)} larger. All outputs match Node.`,
    ...trackedCosts.map(({ workload, encoding, build, bound, issue }) =>
      `Tracked cost: ${build} ${workload} (${encoding}) is judged against ${pct(bound)} until #${issue} is fixed.`),
    `Timing gate mode: ${gateMode === "enforce" ? "enforced" : "report only (does not fail the job)"}.`,
    "",
    "| Workload | Encoding | Annotated vs erased | Wrong hints vs erased | Erased / annotated bytes | Result |",
    "| --- | --- | ---: | ---: | ---: | --- |",
    ...gateRows.map((row) => `| ${[
      row.name, row.encoding, `${formatComparison(row.annotated)} (${pct(row.annotated.bound)})`,
      `${formatComparison(row.wrong)} (${pct(row.wrong.bound)})`,
      `${row.erasedBytes} / ${row.annotatedBytes} (${pct(row.growth)})`,
      [...row.sizeFailures, ...row.timingFailures].length
        ? `**fail**: ${[...row.sizeFailures, ...row.timingFailures].join("; ")}` : "pass",
    ].join(" | ")} |`),
  ] : []),
  ...(results.some(({ stackComparisons }) => stackComparisons.length) ? [
    "",
    `Native stack checks (#976): the default build against \`-Xllvm -tsllvm-stack-guards=0\`, ${rounds} alternating rounds on this runner. Each cell is the median per-round ratio, on over off, with its bootstrap 95% interval. Report only.`,
    "",
    "| Workload | Encoding | Checks on vs off | On / off bytes |",
    "| --- | --- | ---: | ---: |",
    ...results.flatMap(({ name, stackComparisons }) => stackComparisons.map(({ encoding, comparison, onBytes, offBytes }) =>
      `| ${name} | ${encoding} | ${formatComparison(comparison)} | ${onBytes} / ${offBytes} |`)),
  ] : []),
  ...results.filter(({ forcedMissTimings, typed }) => !forcedMissTimings.length && !typed).flatMap(({ name, timings, builds }) => {
    const hinted = timings.filter(({ mode }) => mode.endsWith("+hints"));
    return hinted.length ? [
      "",
      `| ${name} | Hints off (ms) | Hints on (ms) | Hints off build (ms / bytes) | Hints on build (ms / bytes) |`,
      "| --- | ---: | ---: | ---: | ---: |",
      ...hinted.map((timing, i) => {
        const encoding = encodings[i]!;
        const baseline = timings.find((t) => t.mode === encoding)!;
        const offBuild = builds.find((b) => b.mode === encoding)!;
        const onBuild = builds.find((b) => b.mode === timing.mode)!;
        return `| ${[encoding, formatTiming(baseline), formatTiming(timing), formatBuild(offBuild), formatBuild(onBuild)].join(" | ")} |`;
      }),
    ] : [];
  }),
  ...results.filter(({ forcedMissTimings }) => forcedMissTimings.length).flatMap(({ name, timings, forcedMissTimings, builds }) => [
    "",
    `${name} passes the same checksum with a numeric offset and with a string offset that forces each predicted Number guard to miss.`,
    "The p95 is the nearest-rank observation. Each binary is built once and run with both inputs.",
    "",
    "| Encoding | Hints | Numeric (median / p95 ms) | Forced miss (median / p95 ms) | Compile (ms) | Binary (bytes) |",
    "| --- | --- | ---: | ---: | ---: | ---: |",
    ...encodings.flatMap((encoding, i) => [
      [encoding, "erased"], [hintModes[i]!, "annotations"], [wrongHintModes[i]!, "wrong"],
    ].map(([mode, label]) => {
      const numeric = timings.find((t) => t.mode === mode)!;
      const miss = forcedMissTimings.find((t) => t.mode === mode)!;
      const build = builds.find((b) => b.mode === mode)!;
      return `| ${encoding} | ${label} | ${fmt(numeric.medianMs)} / ${fmt(numeric.p95Ms)} | ${fmt(miss.medianMs)} / ${fmt(miss.p95Ms)} | ${fmt(build.compileMs)} | ${build.binaryBytes} |`;
    })),
  ]),
  ...results.filter(({ name }) => name.startsWith("integrity-")).flatMap(({ name, timings, builds }) => [
    "",
    `| ${name} | Own-data reuse on (ms) | Own-data reuse off (ms) | On build (ms / bytes) | Off build (ms / bytes) |`,
    "| --- | ---: | ---: | ---: | ---: |",
    ...encodings.map((encoding, i) => {
      const off = projectionOffModes[i]!;
      const onTime = timings.find(({ mode }) => mode === encoding)!;
      const offTime = timings.find(({ mode }) => mode === off)!;
      const onBuild = builds.find(({ mode }) => mode === encoding)!;
      const offBuild = builds.find(({ mode }) => mode === off)!;
      return `| ${[encoding, formatTiming(onTime), formatTiming(offTime), formatBuild(onBuild), formatBuild(offBuild)].join(" | ")} |`;
    }),
  ]),
  ...results.filter(({ name }) => name === "decimal-parser").flatMap(({ timings, builds }) => [
    "",
    "| Encoding | Automatic parser (ms) | Scalar parser (ms) | Automatic build (ms / bytes) | Scalar build (ms / bytes) |",
    "| --- | ---: | ---: | ---: | ---: |",
    ...encodings.map((encoding, i) => {
      const scalar = scalarDecimalModes[i]!;
      const timing = (mode: NativeMode) => formatTiming(timings.find((sample) => sample.mode === mode)!);
      const build = (mode: NativeMode) => formatBuild(builds.find((sample) => sample.mode === mode)!);
      return `| ${[encoding, timing(encoding), timing(scalar), build(encoding), build(scalar)].join(" | ")} |`;
    }),
  ]),
  ...results.filter(({ name }) => name === "class-layout").flatMap(({ timings }) => [
    "",
    "| Encoding | Class layout prediction on (ms) | Class layout prediction off (ms) |",
    "| --- | ---: | ---: |",
    ...encodings.map((encoding, i) => {
      const on = timings.find(({ mode }) => mode === encoding)!;
      const off = timings.find(({ mode }) => mode === predictionOffModes[i])!;
      return `| ${encoding} | ${formatTiming(on)} | ${formatTiming(off)} |`;
    }),
  ]),
  ...[
    { name: "small-collections", off: collectionLinearOffModes, onLabel: "Linear search", offLabel: "Eager index" },
    { name: "typed-array-byte-search", off: byteSearchOffModes, onLabel: "Byte search", offLabel: "Scalar search" },
  ].flatMap(({ name, off, onLabel, offLabel }) =>
    results.filter((result) => result.name === name).flatMap(({ timings, builds, comparisonMemory }) => [
      "",
      `| Encoding | ${onLabel} (ms) | ${offLabel} (ms) | ${onLabel} peak RSS (KiB) | ${offLabel} peak RSS (KiB) | Bytes |`,
      "| --- | ---: | ---: | ---: | ---: | ---: |",
      ...encodings.map((encoding, i) => {
        const offMode = off[i]!;
        const on = timings.find(({ mode }) => mode === encoding)!;
        const baseline = timings.find(({ mode }) => mode === offMode)!;
        const rss = (key: Mode) => comparisonMemory.find(({ mode }) => mode === key)?.rssKiB ?? "—";
        const build = builds.find(({ mode }) => mode === encoding)!;
        return `| ${encoding} | ${formatTiming(on)} | ${formatTiming(baseline)} | ${rss(encoding)} | ${rss(offMode)} | ${build.binaryBytes} |`;
      }),
    ])),
  ...results.filter(({ mlirPasses }) => mlirPasses.length).flatMap(({ mlirPasses }) => [
    "",
    "MLIR pass qualification uses the same TypeScript hints and preserves all built-ins in every pipeline. Each build matches Node's checksum.",
    "",
    "| Encoding | Pipeline variant | LLVM dialect (bytes) | Allocas | Direct calls | Checked products | Compile (ms) | Binary (bytes) |",
    "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |",
    ...mlirPasses.map(({ encoding, name, irBytes, allocas, calls, checkedProducts, compileMs, binaryBytes }) =>
      `| ${encoding} | ${name} | ${irBytes} | ${allocas} | ${calls} | ${checkedProducts} | ${fmt(compileMs)} | ${binaryBytes} |`),
  ]),
].join("\n") + "\n";

const out = join(ROOT, "out");
mkdirSync(out, { recursive: true });
writeFileSync(join(out, "bench.md"), markdown);
writeFileSync(join(out, "bench.json"), JSON.stringify(report, null, 2) + "\n");
process.stdout.write(markdown);
for (const failure of gateMode === "report" ? timingFailures : []) console.log(`::warning::TypeScript gate (report only): ${failure}`);
if (gateFailures.length) {
  console.error(`TypeScript gate failed:\n${gateFailures.join("\n")}`);
  process.exit(1);
}
