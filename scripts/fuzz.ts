import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, relative, resolve } from "node:path";
import { parseArgs } from "node:util";
import { compare, describeOutputDifference, nodeEnv, termination } from "./differential.ts";
import { fuzzTimezone, generate, generateNegative, reduce, render, type Program } from "./fuzz-program.ts";
import { ROOT, run, testRuntimeLink } from "./lib.ts";

const { values } = parseArgs({
  options: {
    seed: { type: "string", default: "1592639710" },
    cases: { type: "string", default: "100" },
    "budget-ms": { type: "string" },
    "reduce-attempts": { type: "string", default: "80" },
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    output: { type: "string", default: join(ROOT, "out/fuzz") },
    opt: { type: "string" },
    "value-encoding": { type: "string" },
  },
});

function integer(option: "seed" | "cases" | "budget-ms" | "reduce-attempts", min: number, max = Number.MAX_SAFE_INTEGER) {
  const value = Number(values[option]);
  if (!Number.isSafeInteger(value) || value < min || value > max)
    throw new Error(`--${option} must be an integer in [${min}, ${max}]`);
  return value;
}

const first = integer("seed", 1, 0xffffffff);
const count = integer("cases", 1, 0xffffffff - first + 1);
const attempts = integer("reduce-attempts", 0);
if (values.opt !== undefined && !["0", "2"].includes(values.opt))
  throw new Error("--opt must be 0 or 2");
const encoding = values["value-encoding"];
if (encoding !== undefined && !["nanbox", "jsc"].includes(encoding))
  throw new Error("--value-encoding must be nanbox or jsc");

const start = performance.now();
const budget = values["budget-ms"] === undefined ? Infinity : integer("budget-ms", 1);
const remaining = () => Math.floor(budget - (performance.now() - start));
const dir = mkdtempSync(join(tmpdir(), "tsllvm-fuzz-"));
const source = join(dir, "input.js");
const executable = join(dir, "input");
const env = { ...nodeEnv, TZ: fuzzTimezone, TSLLVM_HINTS: "off" };
const compiler = resolve(values.tsllvm!);
const runtimeLink = testRuntimeLink();
const maxOutputBytes = 64 * 1024;
const compileMs = 15_000;
const runMs = 3_000;

interface Divergence {
  signature: string;
  detail: string;
}

function commandOptions(limit: number) {
  return { env, timeoutMs: Math.max(1, Math.min(limit, remaining())), maxOutputBytes, killGroup: true };
}

class BudgetExceeded extends Error {}

async function check(program: Program, flags: string[], negative: boolean, initial = false): Promise<Divergence | undefined> {
  if (remaining() <= 0) throw new BudgetExceeded();
  writeFileSync(source, render(program));
  const oracle = await run([process.execPath, source], commandOptions(runMs));
  if (remaining() <= 0) throw new BudgetExceeded();
  const node = termination(oracle, "node");
  const expected = negative ? node.startsWith("exit 1 (") : node === "exit 0";
  if (!expected) {
    if (initial) throw new Error(`Generated an invalid oracle outcome (${node})\n${oracle.stderr}\n${render(program)}`);
    return;
  }

  rmSync(executable, { force: true });
  const built = await run([compiler, "build", source, "-o", executable, ...flags], {
    ...commandOptions(compileMs), env: { ...env, TSLLVM_RUNTIME_LINK: runtimeLink },
  });
  if (remaining() <= 0) throw new BudgetExceeded();
  if (built.code !== 0 || built.truncated) {
    const diagnostic = built.stderr.toString().replaceAll(source, "<input>").replace(/:\d+:\d+:/g, ":");
    const unsupported = /not supported yet: (.+)/.exec(diagnostic)?.[1];
    return {
      signature: `compile ${termination(built, "native")} ${unsupported ?? diagnostic.split("\n")[0]}`,
      detail: `compiler ${termination(built, "native")}\n${diagnostic}`,
    };
  }

  const got = await run([executable], commandOptions(runMs));
  if (remaining() <= 0) throw new BudgetExceeded();
  const { node: oracleStatus, native, interrupted, stdout } = compare(oracle, got);
  const status = interrupted || oracleStatus !== native ? `${oracleStatus} => ${native}` : undefined;
  // Keep the first mismatching pair of records even if reduction moves it.
  const signature = status ?? (stdout && `stdout ${stdout.expected.toString("hex")}:${stdout.actual.toString("hex")}`);
  if (signature === undefined) return;
  const detail = [`termination: node=${oracleStatus} tsllvm=${native}`];
  if (stdout) detail.push(describeOutputDifference("stdout", stdout));
  if (got.stderr.length) detail.push(`tsllvm stderr:\n${got.stderr}`);
  return { signature, detail: detail.join("\n") };
}

let done = 0;
let failed = 0;
try {
  for (let seed = first; seed < first + count; seed++) {
    const opt = values.opt ?? (seed % 2 ? "2" : "0");
    const variant = encoding ?? (seed % 4 < 2 ? "nanbox" : "jsc");
    const flags = [`-O${opt}`, "-C", `value-encoding=${variant}`];
    for (const negative of [false, true]) {
      const initial = negative ? generateNegative(seed) : generate(seed);
      const mismatch = await check(initial, flags, negative, true);
      if (!mismatch) continue;
      failed++;
      let probes = 0;
      let reduced = initial;
      let detail = mismatch.detail;
      const canProbe = () => probes < attempts && remaining() >= runMs;
      try {
        reduced = await reduce(initial, async (candidate) => {
          ++probes;
          const failure = await check(candidate, flags, negative);
          if (failure?.signature !== mismatch.signature) return false;
          reduced = candidate;
          detail = failure.detail;
          return true;
        }, canProbe);
      } catch (error) {
        if (!(error instanceof BudgetExceeded)) throw error;
      }
      const output = resolve(values.output!, `seed-${seed}-O${opt}-${variant}${negative ? "-negative" : ""}.js`);
      mkdirSync(resolve(values.output!), { recursive: true });
      const fixture = `// fuzz seed ${seed}, -O${opt}, ${variant}, hints off, ${probes} reduction probes\n` +
        `// Node ${process.version} on ${process.platform}/${process.arch}, standalone input.js\n${render(reduced)}`;
      writeFileSync(output, fixture);
      console.error(`FAIL ${relative(ROOT, output)}\n${detail}\n${fixture}`);
    }
    done++;
  }
} catch (error) {
  if (!(error instanceof BudgetExceeded)) throw error;
  console.error(`Fuzz time budget exhausted after ${done}/${count} seeds`);
  process.exitCode = 1;
} finally {
  rmSync(dir, { recursive: true, force: true });
}
console.log(`fuzz: ${done}/${count} seeds processed, ${failed} divergent programs in ${((performance.now() - start) / 1000).toFixed(1)}s`);
if (failed) process.exitCode = 1;
