#!/usr/bin/env node
// A minimal lit: run every `// RUN:` line in the MLIR test roots through bash
// with pipefail, substituting input paths and tool names.
// A platform guard can exit 77 to report a skipped check.
//
// usage: node scripts/filecheck.ts [--opt PATH] [--compiler PATH] [--filecheck PATH] [--shard I/N]

import { delimiter, dirname, join } from "node:path";
import { parseArgs } from "node:util";
import { e2eFixtures } from "./e2e-fixtures.ts";
import { filecheckRuns } from "./filecheck-fixtures.ts";
import { CPUS, inShard, parseShard, pool, ROOT, run } from "./lib.ts";

const { values: opts } = parseArgs({
  options: {
    compiler: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    opt: { type: "string", default: join(ROOT, "target/ci/tsllvm-opt") },
    filecheck: { type: "string", default: "FileCheck" },
    shard: { type: "string", default: "1/1" },
  },
});
const shard = parseShard(opts.shard!, "--shard");

const allRuns = filecheckRuns();
if (!allRuns.length) throw new Error("no FileCheck RUN lines found");
const quote = (value: string) => "'" + value.replaceAll("'", "'\"'\"'") + "'";
const env = {
  ...process.env,
  C_INCLUDE_PATH: [join(ROOT, "third_party/ryu"), process.env.C_INCLUDE_PATH]
    .filter(Boolean).join(delimiter),
};
const substitutions: Record<string, string> = {
  "%e2e": join(ROOT, e2eFixtures),
  "%regexp-archive": join(dirname(opts.compiler!), "libtsllvm_regexp.a"),
  "%tsllvm": opts.compiler!,
  "tsllvm-opt": opts.opt!,
  FileCheck: opts.filecheck!,
};
const runs = allRuns.filter(({ id }) => inShard(id, ...shard));

const results = await pool(runs, CPUS, async ({ file, id, cmd }) => {
  cmd = cmd.replace(/%s|%e2e|%regexp-archive|%tsllvm|tsllvm-opt|FileCheck/g, (token) =>
    quote(token === "%s" ? file : substitutions[token]!),
  );
  const out = await run(["bash", "-o", "pipefail", "-c", cmd], { env });
  if (out.code === 0) return { status: "pass" };
  if (out.code === 77) return { status: "skip", message: `SKIP ${id}` };
  return { status: "fail", message: `FAIL ${id}\n  $ ${cmd}\n${out.stdout}${out.stderr}` };
});

for (const { message } of results) if (message) console.log(message);
const skipped = results.filter(({ status }) => status === "skip").length;
const failed = results.filter(({ status }) => status === "fail").length;
const fileCount = new Set(allRuns.map(({ file }) => file)).size;
console.log(`filecheck: ${runs.length - skipped - failed} passed, ${skipped} skipped, ${failed} failed (${runs.length} RUN lines in ${fileCount} files)`);
if (failed) process.exitCode = 1;
