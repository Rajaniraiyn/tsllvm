// Check executable sizes alongside the existing compatibility smoke tests.
import { mkdtemp, readFile, rm, stat } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { ROOT, run } from "./lib.ts";

const { values } = parseArgs({
  options: { tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") } },
});
const compiler = resolve(values.tsllvm!);
const out = join(ROOT, "out");
const bench: {
  results: { name: string; builds: { mode: string; binaryBytes: number }[] }[];
} = JSON.parse(await readFile(join(out, "bench.json"), "utf8"));
const corpus: {
  results: { id: string; category: string; binaryBytes?: number }[];
} = JSON.parse(await readFile(join(out, "corpus.json"), "utf8"));

const probes = [
  ["hello world", "console/console_hello.js", 18_432],
  ["dynamic console", "console/console_native.js", 73_728],
  ["wrapped console", "console/realm-console-link.js", 425_984],
  ["ordinary locale-named keys", "intl/primitive-locale-own-key.js", 524_288],
  ["private field loop", "objects/private-field-link.js", 524_288],
  ["Temporal.Duration", "temporal/size.js", 655_360],
  ["Temporal.Instant", "temporal/instant-size.js", 786_432],
  ["Temporal.PlainTime", "temporal/plain-time-size.js", 786_432],
  ["Temporal.PlainDate", "temporal/plain-date-size.js", 2_097_152],
] as const;
const work = await mkdtemp(join(tmpdir(), "tsllvm-size-"));
const rows: { name: string; bytes: number | undefined; limit: number }[] = [];
try {
  for (const [name, file, limit] of probes) {
    const source = join(ROOT, "tests/e2e", file);
    const executable = join(work, "probe");
    const built = await run([compiler, "build", source, "-O2", "-o", executable], {
      timeoutMs: 20_000,
      env: { ...process.env, TSLLVM_HINTS: "off" },
    });
    if (built.code !== 0) throw new Error(`${file}: executable size probe failed\n${built.stderr}`);
    rows.push({ name, bytes: (await stat(executable)).size, limit });
  }
} finally {
  await rm(work, { recursive: true, force: true });
}

const smokeLimits = [
  ["hinted-subtraction", 61_440],
  ["bigint", 81_920],
] as const;
for (const [name, limit] of smokeLimits) {
  const builds = bench.results.find((result) => result.name === name)?.builds;
  for (const mode of ["nanbox", "jsc"]) {
    rows.push({ name: `${name} (${mode})`, bytes: builds?.find((build) => build.mode === mode)?.binaryBytes, limit });
  }
}
const euclid = corpus.results.find(({ id, category }) => id === "euclid" && category === "pass");
rows.push({ name: "euclid (corpus)", bytes: euclid?.binaryBytes, limit: 61_440 });

const report = [
  "### Executable size",
  "",
  "Unstripped Linux executables at -O2. Probes and corpus use NaN-boxing.",
  "",
  "| Program | Bytes | Max bytes |",
  "| --- | ---: | ---: |",
  ...rows.map(({ name, bytes, limit }) => `| ${name} | ${bytes ?? "missing"} | ${limit} |`),
  "",
].join("\n");
console.log(report);
for (const { name, bytes, limit } of rows) {
  if (bytes !== undefined && bytes <= limit) continue;
  console.error(bytes === undefined
    ? `EXECUTABLE SIZE: missing measurement for ${name}`
    : `EXECUTABLE SIZE REGRESSION: ${name} is ${bytes} bytes, ${bytes - limit} above the ${limit}-byte limit`);
  process.exitCode = 1;
}
