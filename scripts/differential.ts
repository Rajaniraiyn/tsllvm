import type { Outcome } from "./lib.ts";

export const nodeEnv = {
  ...process.env,
  NO_COLOR: "1",
  NODE_OPTIONS: undefined,
  FORCE_COLOR: undefined,
};

export function termination(outcome: Outcome, engine: "node" | "native"): string {
  if (outcome.timedOut) return "timeout";
  if (outcome.truncated) return "output limit";
  if (outcome.signal) return outcome.signal;
  const status = `exit ${outcome.code}`;
  if (outcome.code === 0) return status;
  const prefix = engine === "node" ? "" : "Uncaught ";
  const pattern = new RegExp(`^${prefix}(Error|[A-Z][A-Za-z]*Error)(?::|$)`, "m");
  const error = pattern.exec(outcome.stderr.toString("utf8"))?.[1];
  return error ? `${status} (${error})` : status;
}

export function compare(want: Outcome, got: Outcome) {
  const node = termination(want, "node");
  const native = termination(got, "native");
  const interrupted = want.timedOut || got.timedOut || want.truncated || got.truncated ||
    want.signal !== null || got.signal !== null;
  return { node, native, interrupted, stdoutDiffers: !want.stdout.equals(got.stdout) };
}
