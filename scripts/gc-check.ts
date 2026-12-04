import { mkdtempSync, rmSync, statSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { parseArgs } from "node:util";
import { ROOT, run } from "./lib.ts";

const { values, positionals } = parseArgs({
  allowPositionals: true,
  options: { "rss-bound": { type: "boolean" } },
});
const compiler = positionals[0] ?? join(ROOT, "target/ci/tsllvm");
const workload = join(ROOT, "tests/e2e/heap/memory-ceiling.js");
const synchronous = join(ROOT, "tests/e2e/heap/synchronous-memory-ceiling.js");
const functions = join(ROOT, "tests/e2e/heap/function-memory-ceiling.js");
const awaits = join(ROOT, "tests/e2e/heap/await-resume-roots.js");
const generators = join(ROOT, "tests/e2e/heap/generator-resume-roots.js");
const collections = join(ROOT, "tests/e2e/heap/collection-storage.js");
// Loops whose garbage comes from method calls, string building and callbacks
// that capture a per-iteration binding (#716).
const libraryLoops = ["string-call-ceiling.js", "string-call-ceiling.mjs", "callback-call-ceiling.js", "callback-call-ceiling.cjs", "required-library-ceiling/main.cjs"]
  .map(name => join(ROOT, "tests/e2e/heap", name));
const env = {
  ...process.env,
  TSLLVM_GC_STATS: undefined,
  TSLLVM_GC_STRESS: undefined,
  TSLLVM_DISABLE_GC: undefined,
};

async function checked(command: string[], extra: NodeJS.ProcessEnv = {}) {
  const start = performance.now();
  const result = await run(command, { timeoutMs: 30_000, env: { ...env, ...extra } });
  const ms = performance.now() - start;
  if (result.code !== 0 || result.timedOut) {
    throw new Error(`${command.join(" ")} failed\n${result.stderr}`);
  }
  return { ...result, ms };
}

function checkMemory(stderr: Buffer) {
  const report = /^tsllvm gc collections=(\d+) live_bytes=(\d+) peak_arena_bytes=(\d+) pause_ns=(\d+) maxrss_kib=(\d+)$/m
    .exec(stderr.toString());
  if (!report) throw new Error(`missing collector statistics\n${stderr}`);
  const [collections, , arena, , rss] = report.slice(1).map(Number);
  if (!collections || !rss || rss > 80 * 1024 || arena! > 32 * 1024 ** 2) {
    throw new Error(`collector did not bound the allocation workload\n${report[0]}`);
  }
  return { report: report[0], rss, collections };
}

async function checkRssGrowth(work: string, encoding: string) {
  for (const fixture of [workload, synchronous, functions, collections, ...libraryLoops]) {
    const executable = join(work, "rss");
    await checked([compiler, "build", fixture, "-O2", "-C", `value-encoding=${encoding}`, "-o", executable]);
    async function measure(scale: string) {
      const expected = await checked([process.execPath, fixture, scale]);
      const actual = await checked([executable, scale], { TSLLVM_GC_STATS: "1" });
      if (!actual.stdout.equals(expected.stdout)) throw new Error(`${fixture} ${scale} output differs from Node`);
      return checkMemory(actual.stderr);
    }
    const short = await measure("1x");
    const long = await measure("10x");
    // A fresh process may fault in more pages before reaching the same
    // steady state. Allow one minimum collection interval of RSS variation.
    const limit = short.rss + 8 * 1024;
    console.log(`${fixture} ${encoding} RSS KiB: 1x=${short.rss} 10x=${long.rss} limit=${limit}`);
    if (long.rss > limit) {
      throw new Error(`peak RSS grew with workload length\n1x: ${short.report}\n10x: ${long.report}`);
    }
  }
}

async function checkCollection(work: string) {
  const expected = (await checked([process.execPath, workload])).stdout;
  const expectedSynchronous = (await checked([process.execPath, synchronous])).stdout;
  const expectedFunctions = (await checked([process.execPath, functions])).stdout;
  const expectedAwait = (await checked([process.execPath, awaits])).stdout;
  const generatorModes = ["sync", "async"];
  const expectedGenerators = await Promise.all(generatorModes.map(async mode =>
    (await checked([process.execPath, generators, mode])).stdout));
  const expectedCollections = (await checked([process.execPath, collections])).stdout;
  for (const encoding of ["nanbox", "jsc"]) {
    const executable = join(work, encoding);
    const loop = join(work, `${encoding}-loop`);
    const calls = join(work, `${encoding}-calls`);
    const resumes = join(work, `${encoding}-resumes`);
    const generator = join(work, `${encoding}-generators`);
    const maps = join(work, `${encoding}-maps`);
    const scalar = join(work, `${encoding}-scalar`);
    const options = ["-O2", "-C", `value-encoding=${encoding}`];
    await checked([compiler, "build", workload, ...options, "-o", executable]);
    await checked([compiler, "build", synchronous, ...options, "-o", loop]);
    await checked([compiler, "build", functions, ...options, "-o", calls]);
    await checked([compiler, "build", awaits, ...options, "-o", resumes]);
    await checked([compiler, "build", generators, ...options, "-o", generator]);
    await checked([compiler, "build", collections, ...options, "-o", maps]);
    await checked([compiler, "build", join(ROOT, "bench/int32-loop.js"), ...options, "-o", scalar]);
    const normal = await checked([executable], { TSLLVM_GC_STATS: "1" });
    const stress = await checked([executable], { TSLLVM_GC_STATS: "1", TSLLVM_GC_STRESS: "1" });
    for (const result of [normal, stress]) {
      if (!result.stdout.equals(expected)) throw new Error(`${encoding} output differs from Node`);
      console.log(`${encoding} ${checkMemory(result.stderr).report}`);
    }
    const synchronousResult = await checked([loop], { TSLLVM_GC_STATS: "1" });
    if (!synchronousResult.stdout.equals(expectedSynchronous)) {
      throw new Error(`${encoding} synchronous output differs from Node`);
    }
    console.log(`${encoding} synchronous loop ${checkMemory(synchronousResult.stderr).report}`);

    const functionResult = await checked([calls], { TSLLVM_GC_STATS: "1", TSLLVM_GC_STRESS: "1" });
    const functionReport = checkMemory(functionResult.stderr);
    if (!functionResult.stdout.equals(expectedFunctions) || functionReport.collections < 16) {
      throw new Error(`${encoding} direct loop failed under forced collection\n${functionReport.report}`);
    }
    console.log(`${encoding} direct call ${functionReport.report}`);

    const resumed = await checked([resumes], { TSLLVM_GC_STATS: "1", TSLLVM_GC_STRESS: "1" });
    const awaitReport = checkMemory(resumed.stderr);
    if (!resumed.stdout.equals(expectedAwait) || awaitReport.collections < 16) {
      throw new Error(`${encoding} await resume did not preserve live roots under collection\n${awaitReport.report}`);
    }
    console.log(`${encoding} await resume ${awaitReport.report}`);

    for (const [index, mode] of generatorModes.entries()) {
      const result = await checked([generator, mode], { TSLLVM_GC_STATS: "1", TSLLVM_GC_STRESS: "1" });
      const report = checkMemory(result.stderr);
      if (!result.stdout.equals(expectedGenerators[index]!) || report.collections < 16) {
        throw new Error(`${encoding} ${mode} generator lost live roots under collection\n${report.report}`);
      }
      console.log(`${encoding} ${mode} generator ${report.report}`);
    }

    const mapResult = await checked([maps], { TSLLVM_GC_STATS: "1" });
    if (!mapResult.stdout.equals(expectedCollections)) {
      throw new Error(`${encoding} Map allocation output differs from Node`);
    }
    console.log(`${encoding} Map allocation ${checkMemory(mapResult.stderr).report}`);

    const timings = { on: [] as number[], off: [] as number[], scalar: [] as number[] };
    for (let sample = 0; sample < 3; sample++) {
      const modes = sample % 2 ? ["off", "on"] as const : ["on", "off"] as const;
      for (const mode of modes) {
        const result = await checked([executable], { TSLLVM_DISABLE_GC: mode === "off" ? "1" : undefined });
        if (!result.stdout.equals(expected)) throw new Error(`${encoding} GC ${mode} output differs from Node`);
        timings[mode].push(result.ms);
      }
      timings.scalar.push((await checked([scalar])).ms);
    }
    const median = (samples: number[]) => samples.toSorted((a, b) => a - b)[1]!.toFixed(2);
    console.log(`${encoding} allocation workload ${statSync(executable).size} bytes, ` +
      `${median(timings.on)} ms with GC, ${median(timings.off)} ms with GC disabled`);
    console.log(`${encoding} allocation-free control ${statSync(scalar).size} bytes, ${median(timings.scalar)} ms`);
  }
}

const work = mkdtempSync(join(tmpdir(), "tsllvm-gc-"));
try {
  if (values["rss-bound"]) {
    for (const encoding of ["nanbox", "jsc"]) {
      await checkRssGrowth(work, encoding);
    }
  } else {
    await checkCollection(work);
  }
} finally {
  rmSync(work, { recursive: true, force: true });
}
