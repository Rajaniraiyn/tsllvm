// Shared helpers for tsllvm's dev scripts. Node runs them directly; its
// built-in TypeScript type stripping means there's no build step.

import { spawn } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync } from "node:fs";
import { availableParallelism } from "node:os";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";

export const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "..");
export const CPUS = availableParallelism();

/** Stable hash partition of test ids into 1-based shards. */
export function inShard(id: string, index: number, count: number): boolean {
  return count === 1 || createHash("sha1").update(id).digest().readUInt32BE(0) % count === index - 1;
}

/** Download a pinned file and verify its digest. */
export async function fetchPinned(url: string, digest: string, algorithm = "sha256"): Promise<Buffer> {
  const response = await fetch(url, { signal: AbortSignal.timeout(120_000) });
  if (!response.ok) throw new Error(`${url}: HTTP ${response.status}`);
  return checkDigest(Buffer.from(await response.arrayBuffer()), digest, url, algorithm);
}

/** Return `bytes` if they hash to `digest`; otherwise throw naming `label`. */
export function checkDigest(bytes: Buffer, digest: string, label: string, algorithm = "sha256"): Buffer {
  if (!hasDigest(bytes, digest, algorithm)) throw new Error(`checksum mismatch for ${label}`);
  return bytes;
}

export function hasDigest(bytes: Buffer, digest: string, algorithm = "sha256"): boolean {
  return createHash(algorithm).update(bytes).digest("hex") === digest;
}

/** Use the reusable native runtime on the default host linker. */
export function testRuntimeLink(): "auto" | "bitcode" | "precompiled" {
  if (process.env.TSLLVM_TEST_FULL_LTO === "1") return "bitcode";
  return process.platform === "linux" && process.env.TSLLVM_CC === undefined
    ? "precompiled"
    : "auto";
}

export function parseShard(value: string, option: string): [index: number, count: number] {
  const [index, count] = value.split("/").map(Number) as [number, number];
  if (!/^\d+\/\d+$/.test(value) || !Number.isSafeInteger(count) || index < 1 || index > count)
    throw new Error(`${option} must be I/N with 1 <= I <= N`);
  return [index, count];
}

export interface Outcome {
  code: number | null;
  signal: NodeJS.Signals | null;
  stdout: Buffer;
  stderr: Buffer;
  timedOut: boolean;
  truncated: boolean;
}

/** Run a command to completion, capturing output, killing it after `timeoutMs`. */
export function run(
  cmd: string[],
  opts: {
    timeoutMs?: number;
    stdin?: string;
    env?: NodeJS.ProcessEnv;
    cwd?: string;
    maxOutputBytes?: number;
    stdoutGate?: string;
    killGroup?: boolean;
  } = {},
): Promise<Outcome> {
  return new Promise((done, fail) => {
    const child = spawn(cmd[0]!, cmd.slice(1), {
      env: opts.env,
      cwd: opts.cwd,
      detached: opts.killGroup && process.platform !== "win32",
      stdio: [opts.stdin === undefined ? "ignore" : "pipe", "pipe", "pipe"],
    });
    const out: Buffer[] = [];
    const err: Buffer[] = [];
    let remaining = opts.maxOutputBytes ?? Infinity;
    let truncated = false;
    function capture(chunks: Buffer[], b: Buffer): void {
      if (b.length > remaining) truncated = true;
      if (remaining > 0) chunks.push(b.subarray(0, remaining));
      remaining = Math.max(0, remaining - b.length);
    }
    child.stdout!.on("data", (b: Buffer) => capture(out, b));
    let gate = opts.stdoutGate;
    let gateTail = "";
    if (gate) {
      child.stdout!.pause();
      child.on("exit", () => child.stdout!.resume());
    }
    child.stderr!.on("data", (b: Buffer) => {
      capture(err, b);
      if (!gate) return;
      const text = gateTail + b.toString("utf8");
      if (text.includes(gate)) {
        gate = undefined;
        child.stdout!.resume();
      } else {
        gateTail = text.slice(1 - gate.length);
      }
    });
    let timedOut = false;
    const timer = opts.timeoutMs
      ? setTimeout(() => {
          timedOut = true;
          if (opts.killGroup && process.platform !== "win32" && child.pid) {
            try {
              process.kill(-child.pid, "SIGKILL");
            } catch (error) {
              if ((error as NodeJS.ErrnoException).code !== "ESRCH") fail(error);
            }
          } else {
            child.kill("SIGKILL");
          }
        }, opts.timeoutMs)
      : undefined;
    child.on("error", fail);
    child.on("close", (code, signal) => {
      clearTimeout(timer);
      done({ code, signal, stdout: Buffer.concat(out), stderr: Buffer.concat(err), timedOut, truncated });
    });
    if (opts.stdin !== undefined) {
      child.stdin!.on("error", () => {}); // the child may exit (crash) before reading everything
      child.stdin!.end(opts.stdin);
    }
  });
}

/** Map over `items` with at most `limit` promises in flight, keeping order. */
export async function pool<T, R>(items: T[], limit: number, f: (t: T, i: number) => Promise<R>): Promise<R[]> {
  const out = Array.from<R>({ length: items.length });
  let next = 0;
  let stopped = false;
  const worker = async () => {
    while (!stopped && next < items.length) {
      const i = next++;
      try {
        out[i] = await f(items[i]!, i);
      } catch (error) {
        stopped = true;
        throw error;
      }
    }
  };
  const workers = await Promise.allSettled(Array.from({ length: Math.min(limit, items.length) }, worker));
  const failed = workers.find((result) => result.status === "rejected");
  if (failed) throw failed.reason;
  return out;
}

/** Find the first of `names` on PATH. */
export function which(...names: string[]): string | undefined {
  const dirs = (process.env.PATH ?? "").split(":");
  for (const n of names) for (const d of dirs) if (existsSync(`${d}/${n}`)) return `${d}/${n}`;
  return undefined;
}


