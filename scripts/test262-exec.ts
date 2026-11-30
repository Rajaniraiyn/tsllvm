// Execute the pinned Test262 suite with the native compiler. The baseline stores
// passing variants. Sharded runs check the baseline entries that fall in their sample; the
// scheduled full run checks every entry.
import { createHash } from "node:crypto";
import { createReadStream, existsSync, globSync, mkdirSync, mkdtempSync, readFileSync, rmSync, symlinkSync } from "node:fs";
import { readFile, rename, rm, writeFile } from "node:fs/promises";
import { basename, dirname, join, relative, resolve } from "node:path";
import { parseArgs } from "node:util";
import { CPUS, parseShard, pool, ROOT, run, testRuntimeLink } from "./lib.ts";
import { compileResult, programFor, runtimeResult, takeCompileTimings } from "./test262-exec-case.ts";
import { type CaseResult, markdown, summarize } from "./test262-exec-report.ts";
import { type Meta, parseMeta } from "./test262-meta.ts";
import { fetchTest262, inShard, variants } from "./test262-suite.ts";

const { values: opts, positionals: prefixes } = parseArgs({
  allowPositionals: true,
  options: {
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    shard: { type: "string", default: "1/1" },
    partition: { type: "string", default: "1/1" },
    opt: { type: "string", default: "2" },
    "optimized-sample": { type: "string" },
    "update-baseline": { type: "boolean" },
    "time-phases": { type: "boolean" },
  },
});
const [index, count] = parseShard(opts.shard!, "--shard");
const [partition, partitions] = parseShard(opts.partition!, "--partition");
if (opts.opt !== "0" && opts.opt !== "2") throw new Error("--opt must be 0 or 2");
const optimizedSample = opts["optimized-sample"]
  ? parseShard(opts["optimized-sample"], "--optimized-sample") : undefined;
if (optimizedSample && opts.opt !== "0") throw new Error("--optimized-sample needs --opt 0");
if (opts["update-baseline"] && (count !== 1 || partitions !== 1 || prefixes.length || opts.opt !== "2"))
  throw new Error("--update-baseline needs a full, unsharded run at -O2");

const t0 = performance.now();
const compiler = resolve(opts.tsllvm!);
const runtimeLink = testRuntimeLink();
const baselinePath = join(ROOT, "conformance/test262-exec.txt");
const baseline = new Set(readFileSync(baselinePath, "utf8").split(/\r?\n/).filter((line) => line && !line.startsWith("#")));
const outDir = join(ROOT, "out");
const test262 = await fetchTest262();
const revision = readFileSync(join(test262, ".revision"), "utf8").trim();
const testDir = join(test262, "test");
const allFiles = globSync("**/*", { cwd: testDir, withFileTypes: true }).filter((entry) => entry.isFile());
const anchor = createHash("sha256").update(JSON.stringify([
  "test262-exec-v2", revision, compiler, process.platform, process.arch, runtimeLink,
  process.env.TSLLVM_CC, process.env.PATH, process.env.LD_LIBRARY_PATH,
]));
for await (const chunk of createReadStream(compiler)) anchor.update(chunk);

interface Case {
  id: string;
  path: string;
  input: string;
  meta: Meta;
  module: boolean;
  strict: boolean;
}
const inScope = (rel: string) => prefixes.length === 0 || prefixes.some((prefix) => rel.startsWith(prefix));
// A separate hash domain spreads a shard and its baseline across partitions,
// including when both divisors are powers of two.
const inPartition = (id: string) => inShard(`partition:${id}`, partition, partitions);
const cases: Case[] = [];
const files = allFiles.map((entry) => relative(testDir, join(entry.parentPath, entry.name))).sort();
for (const rel of files) {
  if (!rel.endsWith(".js") || basename(rel).includes("_FIXTURE") || !inScope(rel)) continue;
  const meta = parseMeta(readFileSync(join(testDir, rel), "utf8"));
  if (meta.negativePhase === "parse" || meta.negativePhase === "early") continue;
  if (meta.negativePhase && meta.negativePhase !== "runtime" && meta.negativePhase !== "resolution")
    throw new Error(`unknown negative phase in ${rel}: ${meta.negativePhase}`);
  if (meta.negativePhase && !meta.negativeType) throw new Error(`missing negative type in ${rel}`);
  for (const [mode, { strict, module }] of variants(meta)) {
    const id = `${rel}:${mode}`;
    if (!inPartition(id) || !inShard(id, index, count)) continue;
    const input = join(mode, module ? rel.replace(/\.js$/, ".mjs") : rel);
    cases.push({ id, path: rel, input, meta, module, strict });
  }
}
if (!cases.length) throw new Error("no execution variants matched");

const cache = join(ROOT, ".cache/test262-exec");
mkdirSync(cache, { recursive: true });
mkdirSync(outDir, { recursive: true });
const work = mkdtempSync(join(cache, "run-"));
const harnessCache = new Map<string, string>();
const runOptions = { maxOutputBytes: 256 * 1024, killGroup: true };
const timePhases = opts["time-phases"];
interface VariantTiming {
  opt: string;
  compileNs?: number;
  phasesNs?: Record<string, number>;
  runNs?: number;
}
const variantTimings: Record<string, VariantTiming> = {};
const elapsedNs = (start: bigint) => Number(process.hrtime.bigint() - start);
let cacheHits = 0;
let results: CaseResult[];
try {
  // Preserve relative module fixture paths, including JSON and binary assets.
  for (const fixture of files.filter((file) => basename(file).includes("_FIXTURE"))) {
    const path = join(testDir, fixture);
    anchor.update(fixture).update("\0").update(readFileSync(path)).update("\0");
    for (const mode of ["sloppy", "strict", "module"]) {
      const staged = join(work, mode, fixture);
      mkdirSync(dirname(staged), { recursive: true });
      symlinkSync(path, staged);
    }
  }
  const context = anchor.digest("hex");
  for (const c of cases) mkdirSync(dirname(join(work, c.input)), { recursive: true });
  results = await pool(cases, CPUS, execute);
  async function execute(c: Case): Promise<CaseResult> {
    const { id, meta } = c;
    const source = await readFile(join(testDir, c.path), "utf8");
    const program = programFor(source, meta, c.strict, (name) => {
      if (!harnessCache.has(name)) harnessCache.set(name, readFileSync(join(test262, "harness", name), "utf8"));
      return harnessCache.get(name)!;
    });
    const expectedPass = baseline.has(id);
    const optimize = expectedPass || (optimizedSample && inShard(`optimized:${id}`, ...optimizedSample));
    const opt = optimize ? "-O2" : `-O${opts.opt}`;
    const timing: VariantTiming | undefined = timePhases ? (variantTimings[id] = { opt }) : undefined;
    const key = createHash("sha256").update(context).update(opt).update(c.input).update("\0").update(program).digest("hex");
    const entry = join(cache, key.slice(0, 2), key.slice(2));
    const executable = `${entry}.exe`;
    const rejected = `${entry}.unsupported`;
    let compileMs: number | undefined;
    if (existsSync(rejected)) {
      cacheHits++;
      return { id, category: "compile-unsupported", detail: await readFile(rejected, "utf8") };
    }
    if (existsSync(executable)) {
      cacheHits++;
    } else {
      const input = join(work, c.input);
      const moduleAlias = c.module ? input.replace(/\.mjs$/, ".js") : undefined;
      const built = `${input}.exe`;
      try {
        await writeFile(input, program);
        if (moduleAlias) symlinkSync(basename(input), moduleAlias);
        const goal = c.module ? [] : ["--script"];
        const start = process.hrtime.bigint();
        const flags = timing ? ["--time-phases"] : [];
        const outcome = await run([compiler, "build", input, "--test262-host", ...goal, opt, ...flags, "-o", built], {
          ...runOptions,
          timeoutMs: 30_000,
          env: { ...process.env, TSLLVM_RUNTIME_LINK: runtimeLink },
        });
        const compileNs = elapsedNs(start);
        compileMs = Math.round(compileNs / 1_000_000);
        if (timing) {
          timing.compileNs = compileNs;
          const phases = takeCompileTimings(outcome);
          if (phases) timing.phasesNs = phases;
        }
        if (process.env.CI && compileMs >= 5000)
          console.log(`Slow compile: ${id} ${opt} ${compileMs}ms`);
        if (outcome.code === 2) throw new Error(`cannot run tsllvm build: ${outcome.stderr}`);
        const result = compileResult(outcome, meta);
        if (!result || result.category === "compile-unsupported") {
          mkdirSync(dirname(entry), { recursive: true });
          if (result) {
            await writeFile(built, result.detail!);
            await rename(built, rejected);
          } else {
            await rename(built, executable);
          }
        }
        if (result) return { id, ...result, phase: "compile", compileMs, opt };
      } finally {
        await Promise.all([
          rm(input, { force: true }),
          rm(built, { force: true }),
          moduleAlias && rm(moduleAlias, { force: true }),
        ]);
      }
    }
    const start = timing && process.hrtime.bigint();
    const outcome = await run([executable], {
      ...runOptions,
      cwd: work,
      timeoutMs: expectedPass ? 10_000 : 5_000,
    });
    if (timing && start !== undefined) timing.runNs = elapsedNs(start);
    return { id, ...runtimeResult(outcome, meta), phase: "runtime", compileMs, opt };
  }
} finally {
  rmSync(work, { recursive: true, force: true });
}

const passed = new Set(results.filter((result) => result.category === "pass").map(({ id }) => id));
const regressions = [...baseline].filter((id) => inScope(id) && inPartition(id) && inShard(id, index, count) && !passed.has(id)).sort();
const scope = [
  `Shard ${opts.shard}`,
  ...(partitions === 1 ? [] : [`Partition ${opts.partition}`]),
  `-O${opts.opt}`,
  ...(optimizedSample ? [`-O2 sample ${opts["optimized-sample"]}`] : []),
  ...prefixes,
].join(" · ");
const report = summarize(results, regressions, revision, scope);
const suffix = partitions === 1 ? "" : `-part${partition}of${partitions}`;
const reportPath = join(outDir, `test262-exec-${index}of${count}${suffix}`);
const json = timePhases
  ? { ...report, timings: { wallNs: Math.round((performance.now() - t0) * 1e6), cacheHits, variants: variantTimings } }
  : report;
await writeFile(`${reportPath}.json`, JSON.stringify(json, null, 2) + "\n");
let summary = markdown(report);
if (prefixes.length) {
  const deltas = prefixes.map((prefix) => {
    const scoped = cases.filter(({ id }) => id.startsWith(prefix));
    const expected = scoped.filter(({ id }) => baseline.has(id)).length;
    const gained = scoped.filter(({ id }) => !baseline.has(id) && passed.has(id)).length;
    const lost = regressions.filter((id) => id.startsWith(prefix)).length;
    return `| ${prefix} | ${expected} | ${gained} | ${lost} |`;
  });
  summary += [
    "", "## Baseline deltas by prefix", "",
    "| Prefix | Baseline | Gained | Lost |", "| --- | ---: | ---: | ---: |",
    ...deltas, "",
  ].join("\n");
}
await writeFile(`${reportPath}.md`, summary);
console.log(summary);
console.log(`${cacheHits} cached builds in ${((performance.now() - t0) / 1000).toFixed(1)}s`);

if (opts["update-baseline"] && !regressions.length) {
  const tmp = `${baselinePath}.${process.pid}.tmp`;
  await writeFile(tmp, "# Passing Test262 execution variants\n" + [...passed].sort().map((id) => id + "\n").join(""));
  await rename(tmp, baselinePath);
}
if (regressions.length) {
  for (const id of regressions) console.error(`REGRESSION: ${id}`);
  process.exitCode = 1;
}
