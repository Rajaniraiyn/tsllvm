// Replays a seed through the normal build-and-compare path in both encodings.
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { parseArgs } from "node:util";
import { ROOT, run } from "./lib.ts";

const { values } = parseArgs({
  options: {
    seed: { type: "string", default: "1592639710" },
    cases: { type: "string", default: "250" },
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
  },
});
const seed = Number(values.seed), count = Number(values.cases);
if (!Number.isSafeInteger(seed) || seed < 1 || seed > 0xffffffff)
  throw new Error("--seed requires a nonzero uint32");
if (!Number.isSafeInteger(count) || count < 1)
  throw new Error("--cases requires a positive integer");

let state = seed;
function next(): number {
  state ^= state << 13;
  state ^= state >>> 17;
  state ^= state << 5;
  return state >>> 0;
}

function integer(bits: number): string {
  let value = 0n;
  for (let filled = 0; filled < bits; filled += 32)
    value = (value << 32n) | BigInt(next());
  value = BigInt.asUintN(bits, value);
  return `(${next() & 1 ? "-" : ""}0x${value.toString(16)}n)`;
}

const sizes = [0, 8, 31, 32, 47, 48, 64, 95, 128, 511, 1536, 2048, 3121];
const operators = ["+", "-", "*", "/", "%", "&", "|", "^", "<<", ">>", "**", "<", ">=", "==", "==="];
const lines = [`// Seed ${seed}`];
for (let i = 0; i < count; i++) {
  const bits = sizes[next() % sizes.length]!;
  const a = integer(bits);
  const op = operators[i % operators.length]!;
  let b = integer(next() & 1 ? bits : sizes[next() % sizes.length]!);
  if (op === "<<" || op === ">>") b = `(${next() % 400 - 200}n)`;
  if (op === "**") b = `(${next() % 9 - 1}n)`;
  if (["<", ">=", "==", "==="].includes(op)) {
    const float = Number(next()) * 2 ** (next() % 1000 - 200) - 0.5;
    b = [b, String(float), JSON.stringify(b.slice(1, -2)), '"-0x1"'][next() % 4]!;
  }
  const base = 2 + next() % 35;
  const width = next() % 400;
  lines.push(
    `try { console.log(${a} ${op} ${b}); } catch (e) { console.log(e.name, e.message); }`,
    `console.log(BigInt.asIntN(${width}, ${a}), BigInt.asUintN(${width}, ${a}), ${a}.toString(${base}));`,
  );
}

const dir = mkdtempSync(join(tmpdir(), "tsllvm-bigint-"));
const fixture = join(dir, "case.js");
writeFileSync(fixture, lines.join("\n"));
for (const encoding of ["nanbox", "jsc"]) {
  const result = await run([
    process.execPath, join(ROOT, "scripts/difftest.ts"), "--tsllvm", values.tsllvm!,
    "--value-encoding", encoding, fixture,
  ], { timeoutMs: 240_000 });
  process.stdout.write(result.stdout);
  process.stderr.write(result.stderr);
  if (result.code !== 0 || result.timedOut)
    throw new Error(`BigInt seed ${seed} failed with ${encoding}. Replay ${fixture}`);
}
rmSync(dir, { recursive: true });
