#!/usr/bin/env bun
// test262 parse-phase conformance for the tsllvm front end.
//
// A test passes iff `tsllvm parse` rejects it exactly when its frontmatter
// says `negative.phase: parse`. conformance/test262-parse.txt lists expected
// failures and works as a ratchet: a new failure fails the run, and so does a
// listed test that now passes (regenerate with --update-baseline).
//
// usage: bun scripts/test262.ts [--tsllvm PATH] [--shard I/N] [--update-baseline] [PREFIX...]

import { existsSync, mkdirSync, rmSync } from "node:fs";
import { join, relative } from "node:path";
import { parseArgs } from "node:util";
import { CPUS, ROOT, decode, run } from "./lib.ts";
import { type Meta, parseMeta } from "./test262-meta.ts";

const { values: opts, positionals: prefixes } = parseArgs({
  allowPositionals: true,
  options: {
    tsllvm: { type: "string", default: join(ROOT, "target/frontend/ci/tsllvm") },
    shard: { type: "string", default: "1/1" },
    "update-baseline": { type: "boolean", default: false },
  },
});
const [shardI, shardN] = opts.shard!.split("/").map(Number) as [number, number];
const update = opts["update-baseline"]!;
if (update && (prefixes.length || shardN !== 1)) throw new Error("--update-baseline needs a full, unsharded run");

type Mode = { module: boolean; strict: boolean };

function variants(meta: Meta): [string, Mode][] {
  const f = (s: string) => meta.flags.has(s);
  if (f("module")) return [["module", { module: true, strict: false }]];
  if (f("raw") || f("noStrict")) return [["sloppy", { module: false, strict: false }]];
  if (f("onlyStrict")) return [["strict", { module: false, strict: true }]];
  return [
    ["sloppy", { module: false, strict: false }],
    ["strict", { module: false, strict: true }],
  ];
}

async function fetchTest262(): Promise<string> {
  const rev = (await Bun.file(join(ROOT, "conformance/test262.revision")).text()).trim();
  const dest = join(ROOT, "third_party/test262");
  const stamp = Bun.file(join(dest, ".revision"));
  if ((await stamp.exists()) && (await stamp.text()).trim() === rev) return dest;
  rmSync(dest, { recursive: true, force: true });
  mkdirSync(dest, { recursive: true });
  const res = await fetch(`https://codeload.github.com/tc39/test262/tar.gz/${rev}`);
  if (!res.ok) throw new Error(`download test262 ${rev}: HTTP ${res.status}`);
  const tar = Bun.spawn(
    ["tar", "-xz", "-C", dest, "--strip-components=1", "--wildcards", "*/test/*", "*/harness/*"],
    { stdin: await res.bytes() },
  );
  if ((await tar.exited) !== 0) throw new Error("tar failed");
  await Bun.write(stamp, rev);
  return dest;
}

interface Case {
  id: string;
  path: string;
  module: boolean;
  strict: boolean;
  expectFail: boolean;
}

/** Feed cases to one `tsllvm parse --batch`, resuming after any input that crashes it. */
async function runBatch(cases: Case[]): Promise<Map<string, string>> {
  const failures = new Map<string, string>();
  let done = 0;
  while (done < cases.length) {
    const rest = cases.slice(done);
    const input = rest.map((c) => JSON.stringify({ path: c.path, module: c.module, strict: c.strict })).join("\n");
    const out = await run([opts.tsllvm!, "parse", "--batch"], { stdin: input + "\n" });
    const lines = decode(out.stdout).split("\n");
    for (const line of lines) {
      if (!line || done === cases.length) continue;
      let r: { ok: boolean };
      try {
        r = JSON.parse(line);
      } catch {
        break; // truncated by a crash
      }
      const c = cases[done++]!;
      if (r.ok === c.expectFail) failures.set(c.id, r.ok ? "accepted invalid" : "rejected valid");
    }
    if (done < cases.length) {
      if (out.code === 0) throw new Error(`tsllvm exited 0 after ${done}/${cases.length} results`);
      failures.set(cases[done++]!.id, "crash");
    }
  }
  return failures;
}

const t0 = performance.now();
const t262 = await fetchTest262();
const testDir = join(t262, "test");
const cases: Case[] = [];
const files = [...new Bun.Glob("**/*.js").scanSync({ cwd: testDir })].filter((f) => !f.includes("_FIXTURE")).sort();
for (const rel of files) {
  if (prefixes.length && !prefixes.some((p) => rel.startsWith(p))) continue;
  const path = join(testDir, rel);
  const meta = parseMeta(await Bun.file(path).text());
  for (const [suffix, mode] of variants(meta)) {
    const id = `${rel}:${suffix}`;
    if (shardN > 1 && Number(BigInt(Bun.hash(id)) % BigInt(shardN)) !== shardI - 1) continue;
    cases.push({ id, path, ...mode, expectFail: meta.negativePhase === "parse" });
  }
}

const chunks = Array.from({ length: CPUS }, (_, i) => cases.filter((_, j) => j % CPUS === i));
const failures = new Map<string, string>();
for (const m of await Promise.all(chunks.map(runBatch))) for (const [k, v] of m) failures.set(k, v);

const total = cases.length;
const passed = total - failures.size;
console.log(
  `test262 parse shard ${opts.shard}: ${passed}/${total} passed (${((100 * passed) / Math.max(total, 1)).toFixed(2)}%) in ${((performance.now() - t0) / 1000).toFixed(1)}s`,
);
const sorted = [...failures.keys()].sort();
const list = sorted.map((k) => k + "\n").join("");
mkdirSync(join(ROOT, "out"), { recursive: true });
await Bun.write(join(ROOT, `out/test262-parse-${shardI}of${shardN}.failures.txt`), list);

const baselinePath = join(ROOT, "conformance/test262-parse.txt");
if (update) {
  await Bun.write(baselinePath, list);
  console.log(`wrote ${failures.size} expected failures to ${relative(ROOT, baselinePath)}`);
  process.exit(0);
}
const inScope = new Set(cases.map((c) => c.id));
const known = new Set(
  existsSync(baselinePath)
    ? (await Bun.file(baselinePath).text()).split("\n").map((l) => l.trim()).filter((l) => l && inScope.has(l))
    : [],
);
const regressions = sorted.filter((k) => !known.has(k));
const fixed = [...known].filter((k) => !failures.has(k));
for (const t of regressions.slice(0, 200)) console.log(`NEW FAILURE (${failures.get(t)}): ${t}`);
for (const t of fixed.slice(0, 200)) console.log(`NOW PASSING (remove from baseline): ${t}`);
if (regressions.length || fixed.length) {
  console.error(
    `${regressions.length} new failures, ${fixed.length} newly passing. If intended: bun scripts/test262.ts --update-baseline`,
  );
  process.exit(1);
}
