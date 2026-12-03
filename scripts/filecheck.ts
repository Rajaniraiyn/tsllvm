#!/usr/bin/env node
// A minimal lit: run every `// RUN:` line of crates/tsllvm-backend/tests/mlir/**/*.mlir
// through bash with pipefail, substituting input paths and tool names.
// A platform guard can exit 77 to report a skipped check.
//
// usage: node scripts/filecheck.ts [--opt PATH] [--compiler PATH] [--filecheck PATH] [--shard I/N]

import { globSync, readFileSync } from "node:fs";
import { delimiter, dirname, join, relative } from "node:path";
import { parseArgs } from "node:util";
import { e2eFixtures } from "./e2e-fixtures.ts";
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

const dir = join(ROOT, "crates/tsllvm-backend/tests/mlir");
const files = globSync("**/*.mlir", { cwd: dir }).map((f) => join(dir, f)).sort();
if (!files.length) throw new Error("no .mlir tests found");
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
const runs = (
  await Promise.all(
    files.map(async (file) =>
      readFileSync(file, "utf8")
        .split("\n")
        .flatMap((line, index) => {
          const cmd = /^\s*\/\/ RUN:(.*)$/.exec(line)?.[1];
          return cmd === undefined ? [] : [{ cmd, line: index + 1 }];
        })
        .map(({ cmd, line }) => ({
          file,
          line,
          cmd: cmd.replace(/%s|%e2e|%regexp-archive|%tsllvm|tsllvm-opt|FileCheck/g, (token) =>
            quote(token === "%s" ? file : substitutions[token]!),
          ),
        })),
    ),
  )
).flat().filter(({ file, line }) => inShard(`${relative(dir, file)}:${line}`, ...shard));

const results = await pool(runs, CPUS, async ({ file, line, cmd }) => {
  const out = await run(["bash", "-o", "pipefail", "-c", cmd], { env });
  if (out.code === 0) return { status: "pass" };
  const location = `${relative(dir, file)}:${line}`;
  if (out.code === 77) return { status: "skip", message: `SKIP ${location}` };
  return { status: "fail", message: `FAIL ${location}\n  $ ${cmd}\n${out.stdout}${out.stderr}` };
});

for (const { message } of results) if (message) console.log(message);
const skipped = results.filter(({ status }) => status === "skip").length;
const failed = results.filter(({ status }) => status === "fail").length;
console.log(`filecheck: ${runs.length - skipped - failed} passed, ${skipped} skipped, ${failed} failed (${runs.length} RUN lines in ${files.length} files)`);
if (failed) process.exitCode = 1;
