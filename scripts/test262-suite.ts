import { createHash } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { ROOT, run } from "./lib.ts";
import type { Meta } from "./test262-meta.ts";

type Mode = { module: boolean; strict: boolean };

export function variants(meta: Meta): [string, Mode][] {
  const f = (s: string) => meta.flags.has(s);
  if (f("module")) return [["module", { module: true, strict: false }]];
  if (f("raw") || f("noStrict")) return [["sloppy", { module: false, strict: false }]];
  if (f("onlyStrict")) return [["strict", { module: false, strict: true }]];
  return [
    ["sloppy", { module: false, strict: false }],
    ["strict", { module: false, strict: true }],
  ];
}

export async function fetchTest262(): Promise<string> {
  const rev = readFileSync(join(ROOT, "conformance/test262.revision"), "utf8").trim();
  const root = join(ROOT, "third_party/test262");
  const pinned = (dir: string) => {
    const stamp = join(dir, ".revision");
    return existsSync(stamp) && readFileSync(stamp, "utf8").trim() === rev;
  };
  // Reuse checkouts cached by the parse runner before it shared this helper.
  if (pinned(root)) return root;
  const dest = join(root, rev);
  if (pinned(dest)) return dest;
  mkdirSync(dirname(dest), { recursive: true });
  const scratch = mkdtempSync(join(dirname(dest), ".test262-"));
  try {
    const res = await fetch(`https://codeload.github.com/tc39/test262/tar.gz/${rev}`);
    if (!res.ok) throw new Error(`download test262 ${rev}: HTTP ${res.status}`);
    const tarball = join(scratch, "test262.tar.gz");
    writeFileSync(tarball, Buffer.from(await res.arrayBuffer()));
    const prefix = `test262-${rev}`;
    const tar = await run(["tar", "-xzf", tarball, "-C", scratch, "--strip-components=1", `${prefix}/test`, `${prefix}/harness`]);
    if (tar.code !== 0) throw new Error(`tar failed: ${tar.stderr}`);
    rmSync(tarball);
    writeFileSync(join(scratch, ".revision"), rev);
    try {
      renameSync(scratch, dest);
    } catch (error) {
      if (!pinned(dest)) throw error;
    }
    return dest;
  } finally {
    rmSync(scratch, { recursive: true, force: true });
  }
}

export function inShard(id: string, index: number, count: number): boolean {
  return count === 1 || createHash("sha1").update(id).digest().readUInt32BE(0) % count === index - 1;
}
