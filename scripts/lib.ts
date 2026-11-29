// Shared helpers for tsllvm's dev scripts (run with Bun).

import { resolve } from "node:path";

export const ROOT = resolve(import.meta.dir, "..");

export interface Outcome {
  code: number | null;
  stdout: Uint8Array;
  stderr: Uint8Array;
  timedOut: boolean;
}

/** Run a command to completion, capturing output, killing it after `timeoutMs`. */
export async function run(
  cmd: string[],
  opts: { timeoutMs?: number; stdin?: string; env?: Record<string, string | undefined> } = {},
): Promise<Outcome> {
  const proc = Bun.spawn(cmd, {
    stdin: opts.stdin === undefined ? "ignore" : new TextEncoder().encode(opts.stdin),
    stdout: "pipe",
    stderr: "pipe",
    env: opts.env,
  });
  let timedOut = false;
  const timer = opts.timeoutMs
    ? setTimeout(() => {
        timedOut = true;
        proc.kill("SIGKILL");
      }, opts.timeoutMs)
    : undefined;
  const [stdout, stderr, code] = await Promise.all([
    new Response(proc.stdout).bytes(),
    new Response(proc.stderr).bytes(),
    proc.exited,
  ]);
  clearTimeout(timer);
  return { code: proc.signalCode ? null : code, stdout, stderr, timedOut };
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

export const CPUS = navigator.hardwareConcurrency || 2;

export function decode(b: Uint8Array): string {
  return new TextDecoder().decode(b);
}
