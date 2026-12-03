import { isUtf8 } from "node:buffer";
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
  const stderr = outcome.stderr.toString("utf8");
  const nodeStyle = /\n\nNode\.js v\d+\.\d+\.\d+\n$/.test(stderr);
  const prefix = nodeStyle ? "\\[?" : engine === "node" ? "" : "Uncaught ";
  const pattern = new RegExp(`^${prefix}(Error|[A-Z][A-Za-z]*Error)(?::|\\]?$)`, "m");
  const error = pattern.exec(stderr)?.[1];
  return error ? `${status} (${error})` : status;
}

export function firstDifferingRecord(want: Buffer, got: Buffer) {
  if (want.equals(got)) return;
  let offset = 0;
  for (let line = 1; offset < want.length || offset < got.length; line++) {
    const record = (output: Buffer) => {
      const newline = output.indexOf(10, offset);
      return output.subarray(offset, newline === -1 ? output.length : newline + 1);
    };
    const expected = record(want);
    const actual = record(got);
    if (!expected.equals(actual)) {
      let column = 0;
      while (column < expected.length && column < actual.length && expected[column] === actual[column]) column++;
      return { line, offset, column, expected, actual };
    }
    offset += expected.length;
  }
}

export function describeOutputDifference(stream: "stdout" | "stderr", difference: NonNullable<ReturnType<typeof firstDifferingRecord>>) {
  const { line, offset, column, expected, actual } = difference;
  const start = Math.max(0, column - 64);
  const end = column + 64;
  const show = (record: Buffer) => {
    if (!record.length) return "<EOF>";
    const bytes = record.subarray(start, end);
    const preview = isUtf8(bytes) ? JSON.stringify(bytes.toString("utf8")) : `hex ${bytes.toString("hex")}`;
    return `${start ? "…" : ""}${preview}${record.length > end ? "…" : ""}`;
  };
  return `${stream} differs at line ${line}, byte offset ${offset + column} (zero-based):\n` +
    `  - node   ${show(expected)}\n  + tsllvm ${show(actual)}`;
}

export function describeStreamDifferences(want: Outcome, got: Outcome): string[] {
  const details: string[] = [];
  for (const stream of ["stdout", "stderr"] as const) {
    const difference = firstDifferingRecord(want[stream], got[stream]);
    if (difference) details.push(describeOutputDifference(stream, difference));
  }
  return details;
}

export function compare(want: Outcome, got: Outcome) {
  const node = termination(want, "node");
  const native = termination(got, "native");
  const interrupted = want.timedOut || got.timedOut || want.truncated || got.truncated ||
    want.signal !== null || got.signal !== null;
  return { node, native, interrupted, stdout: firstDifferingRecord(want.stdout, got.stdout) };
}
