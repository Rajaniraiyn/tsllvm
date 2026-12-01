#!/usr/bin/env node
// A seed generates one bounded program. Keep host races out of the oracle:
// the initial immediate owns the first timer and each timer owns the next.
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { describeStreamDifferences, termination } from "./differential.ts";
import { ROOT, run, testRuntimeLink } from "./lib.ts";

const { values } = parseArgs({
  options: {
    seed: { type: "string", default: "1" },
    runs: { type: "string", default: "8" },
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
  },
});
const first = Number(values.seed);
const runs = Number(values.runs);
if (!Number.isSafeInteger(first) || !Number.isSafeInteger(runs) || runs < 1)
  throw new Error("expected an integer seed and a positive run count");

function generate(seed: number): string {
  let state = seed | 0;
  let nextId = 0;
  function pick(bound: number): number {
    state = (Math.imul(state, 1664525) + 1013904223) | 0;
    return (state >>> 16) % bound;
  }

  function block(depth: number): string {
    const id = nextId++;
    const mark = `console.log("run", ${id});`;
    if (depth === 0) return mark;
    const child = block(depth - 1);
    const peer = block(depth - 1);
    const head = `console.log("register", ${id});`;
    switch (pick(6)) {
      case 0: return `${head} queueMicrotask(() => { ${mark} ${child} }); ${peer}`;
      case 1: return `${head} process.nextTick(() => { ${mark} ${child} }); ${peer}`;
      case 2:
        return `${head} Promise.resolve(${id}).then(() => { ${mark} ${child} }); ${peer}`;
      case 3:
        return `${head} (async () => { await ${id}; ${mark} ${child} })(); ${peer}`;
      case 4:
        return `${head} Promise.resolve({ then(resolve) { ${mark} resolve(${id}); } })
          .then(() => { ${child} }); ${peer}`;
      default:
        return `${head} Promise.reject(${id}).catch(() => { ${mark} ${child} }); ${peer}`;
    }
  }

  return `${seed % 2 ? "" : "export {};"}\n
    ${block(3)}
    const cancel = setImmediate(() => console.log("unreachable"));
    queueMicrotask(() => clearImmediate(cancel));
    setImmediate(() => {
      console.log("immediate");
      ${block(2)}
      setTimeout(() => {
        console.log("timer");
        ${block(2)}
        setTimeout(() => { console.log("next timer"); ${block(2)} }, 2);
      }, 2);
    });`;
}

const runtimeLink = testRuntimeLink();
const dir = mkdtempSync(join(tmpdir(), "tsllvm-async-fuzz-"));
try {
  for (let seed = first; seed < first + runs; ++seed) {
    const source = generate(seed);
    const path = join(dir, seed % 2 ? "input.cjs" : "input.mjs");
    const binary = join(dir, "input");
    writeFileSync(path, source);
    const opt = seed % 2 ? "2" : "0";
    const encoding = seed % 4 < 2 ? "nanbox" : "jsc";
    const built = await run([
      resolve(values.tsllvm!), "build", path, "-o", binary,
      `-O${opt}`, "-C", `value-encoding=${encoding}`,
    ], { timeoutMs: 180_000, env: { ...process.env, TSLLVM_RUNTIME_LINK: runtimeLink } });
    const replay = `seed ${seed}, Node ${process.version}, ${process.platform}-${process.arch}\n${source}`;
    if (built.code !== 0)
      throw new Error(`${replay}\nCompiler failed\n${built.stderr}`);
    const [node, native] = await Promise.all([
      run([process.execPath, path], { timeoutMs: 5000 }),
      run([binary], { timeoutMs: 5000 }),
    ]);
    const differences = describeStreamDifferences(node, native);
    if (node.timedOut || native.timedOut || native.code !== node.code || differences.length) {
      const status = `Node ${termination(node, "node")}, native ${termination(native, "native")}`;
      throw new Error([replay, status, ...differences].join("\n"));
    }
  }
  console.log(`Compared ${runs} generated async programs against Node.`);
} finally {
  rmSync(dir, { recursive: true, force: true });
}
