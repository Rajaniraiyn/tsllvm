// Shared helpers for tsllvm's dev scripts. Node runs them directly; its
// built-in TypeScript type stripping means there's no build step.

import { spawn } from "node:child_process";
import { existsSync } from "node:fs";
import { availableParallelism } from "node:os";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";

export const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "..");
export const CPUS = availableParallelism();

export interface Outcome {
  code: number | null;
  stdout: Buffer;
  stderr: Buffer;
  timedOut: boolean;
}

/** Run a command to completion, capturing output, killing it after `timeoutMs`. */
export function run(
  cmd: string[],
  opts: { timeoutMs?: number; stdin?: string; env?: NodeJS.ProcessEnv } = {},
): Promise<Outcome> {
  return new Promise((done, fail) => {
    const child = spawn(cmd[0]!, cmd.slice(1), {
      env: opts.env,
      stdio: [opts.stdin === undefined ? "ignore" : "pipe", "pipe", "pipe"],
    });
    const out: Buffer[] = [];
    const err: Buffer[] = [];
    child.stdout!.on("data", (b: Buffer) => out.push(b));
    child.stderr!.on("data", (b: Buffer) => err.push(b));
    let timedOut = false;
    const timer = opts.timeoutMs
      ? setTimeout(() => {
          timedOut = true;
          child.kill("SIGKILL");
        }, opts.timeoutMs)
      : undefined;
    child.on("error", fail);
    child.on("close", (code) => {
      clearTimeout(timer);
      done({ code, stdout: Buffer.concat(out), stderr: Buffer.concat(err), timedOut });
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
  const worker = async () => {
    while (next < items.length) {
      const i = next++;
      out[i] = await f(items[i]!, i);
    }
  };
  await Promise.all(Array.from({ length: Math.min(limit, items.length) }, worker));
  return out;
}

/** Find the first of `names` on PATH. */
export function which(...names: string[]): string | undefined {
  const dirs = (process.env.PATH ?? "").split(":");
  for (const n of names) for (const d of dirs) if (existsSync(`${d}/${n}`)) return `${d}/${n}`;
  return undefined;
}


