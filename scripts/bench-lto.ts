// Bounded deployment-unit experiment using the same workloads and Node oracle
// as bench.ts. The external pipelines start from the linked -O0 bitcode.
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { nodeEnv } from "./differential.ts";
import { ROOT, run } from "./lib.ts";

const { values } = parseArgs({
  options: {
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    filter: { type: "string" },
  },
});
const compiler = resolve(values.tsllvm!);
const regexp = join(dirname(compiler), "libtsllvm_regexp.a");
const cases = ["hot-startup", "hot-array", "hot-closure"].filter(
  (name) => !values.filter || name === values.filter,
);
if (!cases.length) throw new Error("no selected LTO benchmark");
const work = mkdtempSync(join(tmpdir(), "tsllvm-lto-"));
const runs = 11;

type Cost = { wallMs: number; peakKiB: number };
const total = (...stages: Cost[]): Cost => ({
  wallMs: stages.reduce((sum, stage) => sum + stage.wallMs, 0),
  peakKiB: Math.max(...stages.map((stage) => stage.peakKiB)),
});

async function checked(args: string[], cwd: string) {
  const start = performance.now();
  const result = await run(args, { cwd, env: nodeEnv, timeoutMs: 180_000, killGroup: true });
  if (result.code !== 0)
    throw new Error(`${args.join(" ")}: ${result.signal ?? result.code}\n${result.stderr}`);
  return { ms: performance.now() - start, output: result.stdout };
}

async function probe(args: string[]) {
  try {
    const outcome = await run(args, { cwd: work, env: nodeEnv, timeoutMs: 5_000 });
    const status = outcome.timedOut ? "timed out" : outcome.signal ?? `exit ${outcome.code}`;
    const detail = (outcome.stderr.length ? outcome.stderr : outcome.stdout).toString().trim();
    return { available: outcome.code === 0, detail: detail || `${args[0]}: ${status}` };
  } catch (error) {
    if ((error as NodeJS.ErrnoException).code !== "ENOENT") throw error;
    return { available: false, detail: `${args[0]} is absent` };
  }
}

async function study(name: string) {
  const cwd = join(work, name);
  mkdirSync(cwd);
  const source = join(ROOT, "bench", `${name}.js`);
  const oracle = (await checked([process.execPath, source], cwd)).output;
  const step = async (...args: string[]) => {
    const time = await checked(["time", "-f", "%M", "-o", "peak", ...args], cwd);
    const peakKiB = Number(readFileSync(join(cwd, "peak"), "utf8").trim());
    if (!Number.isSafeInteger(peakKiB) || peakKiB <= 0)
      throw new Error(`invalid peak RSS for ${args[0]}`);
    return { wallMs: time.ms, peakKiB, output: time.output };
  };
  const compile = (output: string, ...flags: string[]) =>
    step(compiler, "build", source, "-o", output, ...flags);
  const object = (input: string, output: string) =>
    step("llc", "-O2", "-filetype=obj", "-relocation-model=pic", input, "-o", output);
  const link = (output: string, ...objects: string[]) =>
    step("cc", ...objects, regexp, "-lm", "-Wl,--strip-debug", "-o", output);
  const opt = (input: string, output: string, pipeline: string, ...flags: string[]) =>
    step("opt", `-passes=${pipeline}`, ...flags, input, "-o", output);
  const builds = new Map<string, Cost>();
  builds.set("default", await compile("default", "-O2", "--runtime-link=bitcode"));
  builds.set("precompiled", await compile("precompiled", "-O2", "--runtime-link=precompiled"));
  builds.set("literal-specialization", await compile("literal-specialization", "-O2", "-Xllvm", "-funcspec-for-literal-constant=true"));
  builds.set("outlining", await compile("outlining", "-O2", "-C", "hot-cold-splitting=on"));

  const bitcode = await compile("linked.bc", "-O0", "--emit=llvm-bc");
  const baseline = await opt("linked.bc", "linked-default.bc", "default<O2>");
  const baselineObject = await object("linked-default.bc", "linked-default.o");
  builds.set("linked-default", total(bitcode, baseline, baselineObject, await link("linked-default", "linked-default.o")));

  const prelink = await opt("linked.bc", "prelink.bc", "lto-pre-link<O2>");
  for (const [mode, input, prepare] of [
    ["full-post-link", "linked.bc", bitcode],
    ["full-pre-post-link", "prelink.bc", total(bitcode, prelink)],
  ] as const) {
    const optimize = await opt(input, "full.bc", "lto<O2>");
    const codegen = await object("full.bc", "full.o");
    builds.set(mode, total(prepare, optimize, codegen, await link(mode, "full.o")));
  }

  const split = await step("llvm-split", "-j", "2", "-o", "split", "linked.bc");
  const thinInputs = ["thin0.bc", "thin1.bc"];
  const summary = [];
  const symbols = new Map<string, [file: string, name: string, defined: boolean][]>();
  for (const [index, file] of thinInputs.entries()) {
    summary.push(await opt(`split${index}`, file, "thinlto-pre-link<O2>", "-module-summary"));
    const table = await step("llvm-lto2", "dump-symtab", file);
    summary.push(table);
    for (const [, flags, symbol] of table.output.toString().matchAll(/^([A-Z-]{8}) (.+)$/gm)) {
      const entries = symbols.get(symbol!) ?? [];
      entries.push([file, symbol!, !flags!.includes("U")]);
      symbols.set(symbol!, entries);
    }
  }
  const resolutions = [];
  for (const [symbol, entries] of symbols) {
    const prevailing = entries.findIndex(([, , defined]) => defined);
    for (const [index, [file, name]] of entries.entries()) {
      const resolution = index === prevailing ? `pl${symbol === "main" ? "x" : ""}`
        : prevailing >= 0 ? "l" : "";
      resolutions.push("-r", `${file},${name},${resolution}`);
    }
  }
  const thin = await step("llvm-lto2", "run", "-O2", "-thinlto-threads=2", "-relocation-model=pic",
    "-o", "thin", ...thinInputs, ...resolutions);
  builds.set("thin-import", total(bitcode, split, ...summary, thin, await link("thin-import", "thin.1", "thin.2")));

  const instrument = await opt("linked.bc", "instrumented.bc", "default<O2>", "-pgo-kind=pgo-instr-gen-pipeline");
  const instrumentObject = await object("instrumented.bc", "instrumented.o");
  const instrumentLink = await step("clang-23", "-fprofile-generate", "instrumented.o", regexp, "-lm", "-o", "instrumented");
  const training = await checked(["env", "LLVM_PROFILE_FILE=train.profraw", "./instrumented"], cwd);
  if (!training.output.equals(oracle)) throw new Error(`${name}: profile training output differs from Node`);
  const merge = await step("llvm-profdata", "merge", "train.profraw", "-o", "train.profdata");
  const profile = await opt("linked.bc", "profiled.bc", "default<O2>", "-pgo-kind=pgo-instr-use-pipeline", "-profile-file=train.profdata");
  const profileObject = await object("profiled.bc", "profiled.o");
  builds.set("instrumentation-pgo", total(bitcode, profile, profileObject, await link("instrumentation-pgo", "profiled.o")));

  const samples = new Map([...builds.keys()].map((mode) => [mode, [] as number[]]));
  const modes = [...builds.keys()];
  for (let sample = 0; sample < runs; sample++) {
    for (const [index] of modes.entries()) {
      const mode = modes[(index + sample) % modes.length]!;
      const { ms, output } = await checked([`./${mode}`], cwd);
      if (!output.equals(oracle)) throw new Error(`${name} ${mode}: output differs from Node`);
      samples.get(mode)!.push(ms);
    }
  }

  const results = [];
  for (const [mode, build] of builds) {
    const sections = (await checked(["llvm-size", "--format=sysv", mode], cwd)).output.toString();
    const text = /^\.text\s+(\d+)\s/m.exec(sections);
    if (!text) throw new Error(`${name} ${mode}: missing ELF .text section`);
    const symbols = (await checked(["llvm-nm", "--defined-only", mode], cwd)).output.toString();
    if (name === "hot-startup" &&
        /tsllvm_decimal_from_chars|power_of_five_128|tsllvm_regexp_compile_linked/.test(symbols))
      throw new Error(`${mode}: unused provider retained`);
    const medianMs = samples.get(mode)!.toSorted((a, b) => a - b)[runs >> 1]!;
    results.push({ mode, ...total(build), medianMs, textBytes: Number(text[1]) });
  }
  const trainingBuild = total(bitcode, instrument, instrumentObject, instrumentLink, merge);
  return { name, results, trainingBuild, trainingMs: training.ms };
}

try {
  const results = [];
  for (const name of cases) results.push(await study(name));
  const sampling = await probe(["perf", "stat", "-e", "cycles:u", "true"]);
  const bolt = await probe(["llvm-bolt", "--version"]);
  const markdown = [
    `${runs} fresh processes per mode with output checked against Node. Build measurements are single samples.`,
    "",
    "| Workload | Pipeline | Build (ms) | Peak RSS (KiB) | Run median (ms) | ELF text (bytes) |",
    "| --- | --- | ---: | ---: | ---: | ---: |",
    ...results.flatMap(({ name, results }) => results.map(({ mode, wallMs, peakKiB, medianMs, textBytes }) =>
      `| ${name} | ${mode} | ${wallMs.toFixed(2)} | ${peakKiB} | ${medianMs.toFixed(2)} | ${textBytes} |`)),
    "",
    ...results.map(({ name, trainingBuild, trainingMs }) =>
      `${name} profile training: ${trainingBuild.wallMs.toFixed(2)} ms build and merge, ${trainingMs.toFixed(2)} ms execution, ${trainingBuild.peakKiB} KiB build peak RSS.`),
    "",
    `Hardware sampling: ${sampling.available ? "available" : sampling.detail.replaceAll(/\s+/g, " ")}`,
    `Post-link BOLT: ${bolt.available ? "available" : bolt.detail.replaceAll(/\s+/g, " ")}`,
  ].join("\n") + "\n";
  const out = join(ROOT, "out");
  mkdirSync(out, { recursive: true });
  writeFileSync(join(out, "bench-lto.md"), markdown);
  writeFileSync(join(out, "bench-lto.json"), JSON.stringify({ runs, results, sampling, bolt }, null, 2) + "\n");
  console.log(markdown);
} finally {
  rmSync(work, { recursive: true, force: true });
}
