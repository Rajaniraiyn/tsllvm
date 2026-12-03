// Compare the opt-in immutable ESM image with ordinary module evaluation.
import { mkdirSync, mkdtempSync, rmSync, statSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { nodeEnv } from "./differential.ts";
import { ROOT, run } from "./lib.ts";

const { values } = parseArgs({
  options: { tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") } },
});
const tsllvm = resolve(values.tsllvm!);
const iterations = 31;
const median = (samples: number[]) => samples.toSorted((a, b) => a - b)[samples.length >> 1]!;
const work = mkdtempSync(join(tmpdir(), "tsllvm-module-image-"));

async function checked(args: string[], cwd: string) {
  const start = performance.now();
  const result = await run(args, { cwd, env: nodeEnv, timeoutMs: 120_000, killGroup: true });
  if (result.code !== 0) throw new Error(`${args.join(" ")}: ${result.signal ?? result.code}\n${result.stderr}`);
  return { ...result, ms: performance.now() - start };
}

async function compare(count: number) {
  const cwd = join(work, String(count));
  mkdirSync(cwd);
  const names = Array.from({ length: count }, (_, i) => `label${i}`);
  const labels = names.join(", ");
  const write = (name: string, body: string) => writeFileSync(join(cwd, name), body);
  write("prefix.mjs", "export const prefix = 'application/vnd.example.' + 'resource-';\n");
  write("labels.mjs", [
    "import { prefix } from './prefix.mjs';",
    ...names.map((name) => `export const ${name} = prefix + '${name}' + '+json';`),
  ].join("\n"));
  write("main.mjs", [
    `import { ${labels} } from './labels.mjs';`,
    `console.log([${labels}].join(','));`,
  ].join("\n"));
  const oracle = (await checked([process.execPath, "main.mjs"], cwd)).stdout;
  // Verify that the generated dependency graph exercises the optimization.
  const ir = (await checked([tsllvm, "build", "main.mjs", "--module-image", "--emit=dyn", "-o", "-"], cwd)).stdout;
  if ([...ir.toString().matchAll(/dyn\.image_string /g)].length !== count + 1)
    throw new Error("unexpected module image contents");

  const modes = ["baseline", "image"];
  const costs = new Map(modes.map((mode) => [mode, [] as { ms: number; rss: number }[]]));
  for (let sample = 0; sample < 3; sample++) {
    for (const mode of sample % 2 === 0 ? modes : modes.toReversed()) {
      const flags = mode === "image" ? ["--module-image"] : [];
      const result = await checked(["/usr/bin/time", "-f", "%M", tsllvm, "build", "main.mjs", "-o", mode, ...flags], cwd);
      const rss = Number(result.stderr.toString().trim());
      if (!Number.isSafeInteger(rss) || rss <= 0) throw new Error("invalid compiler peak RSS");
      costs.get(mode)!.push({ ms: result.ms, rss });
    }
  }
  const results = [];
  for (const mode of modes) {
    const build = costs.get(mode)!;
    const relocations = (await checked(["readelf", "-rW", mode], cwd)).stdout.toString();
    results.push({
      mode,
      buildMs: median(build.map(({ ms }) => ms)),
      peakKiB: median(build.map(({ rss }) => rss)),
      bytes: statSync(join(cwd, mode)).size,
      relocations: [...relocations.matchAll(/\bR_[A-Z0-9_]+\b/g)].length,
      startup: [] as number[],
      minor: [] as number[],
      major: [] as number[],
    });
  }
  for (let i = 0; i < iterations; i++) {
    for (const result of i % 2 === 0 ? results : results.toReversed()) {
      const exe = `./${result.mode}`;
      const launched = await checked([exe], cwd);
      const faults = await checked(["/usr/bin/time", "-f", "%R %F", exe], cwd);
      if (!launched.stdout.equals(oracle) || !faults.stdout.equals(oracle))
        throw new Error(`${exe} output differs from Node`);
      const [minor, major] = faults.stderr.toString().trim().split(" ").map(Number);
      if (!Number.isSafeInteger(minor) || !Number.isSafeInteger(major))
        throw new Error("invalid GNU time counters");
      result.startup.push(launched.ms);
      result.minor.push(minor!);
      result.major.push(major!);
    }
  }
  return { count, results };
}

try {
  const comparisons = [await compare(4), await compare(128)];
  const markdown = [
    `${iterations} alternating fresh launches per mode with warm file caches. Node checks stdout on every launch. Build time and peak RSS are medians of three builds.`,
    "",
    "| Labels | Mode | Build (ms) | Build peak RSS (KiB) | Startup median (ms) | Startup min–max (ms) | Minor faults | Major faults | ELF relocations | Linked bytes |",
    "| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ...comparisons.flatMap(({ count, results }) => results.map((result) => {
      const { mode, buildMs, peakKiB, startup, minor, major, relocations, bytes } = result;
      return `| ${count} | ${mode} | ${buildMs.toFixed(2)} | ${peakKiB} | ${median(startup).toFixed(3)} | ${Math.min(...startup).toFixed(3)}–${Math.max(...startup).toFixed(3)} | ${median(minor)} | ${median(major)} | ${relocations} | ${bytes} |`;
    })),
  ].join("\n") + "\n";
  const out = join(ROOT, "out");
  mkdirSync(out, { recursive: true });
  writeFileSync(join(out, "bench-module-image.md"), markdown);
  writeFileSync(join(out, "bench-module-image.json"), JSON.stringify(comparisons, null, 2) + "\n");
  process.stdout.write(markdown);
} finally {
  rmSync(work, { recursive: true, force: true });
}
