#!/usr/bin/env node
// Typed benchmark workloads: annotated TypeScript copies of JavaScript
// benchmarks. Each copy adds types only, so stripping it gives back the
// pinned JavaScript and the erased build compiles the same program.
// usage: node scripts/typed-bench.ts

import { readFileSync } from "node:fs";
import { stripTypeScriptTypes } from "node:module";
import { join } from "node:path";
import { fetchSource } from "./corpus-fetch.ts";
import { ROOT } from "./lib.ts";

export interface TypedWorkload {
  name: string;
  typed: string;
  // A file under bench/, or a file of the pinned Octane source.
  javascript: { bench: string } | { octane: string };
}

export const typedWorkloads: TypedWorkload[] = [
  { name: "class-layout", typed: "bench/typed/class-layout.ts", javascript: { bench: "bench/class-layout.js" } },
  { name: "octane-richards", typed: "bench/typed/octane-richards.ts", javascript: { octane: "richards.js" } },
  { name: "octane-deltablue", typed: "bench/typed/octane-deltablue.ts", javascript: { octane: "deltablue.js" } },
];

// Type stripping replaces annotations with spaces. Drop whitespace next to
// punctuation and collapse the rest, so `f(a        , b)` equals `f(a, b)`
// while `return x` still differs from `returnx`.
export function normalize(source: string): string {
  return source.replace(/\s+/g, " ").replace(/ ?([^\w$ ]) ?/g, "$1").trim();
}

export async function checkTypedWorkloads(workloads = typedWorkloads): Promise<string[]> {
  const octane = workloads.some(({ javascript }) => "octane" in javascript)
    ? await fetchSource("octane")
    : new Map<string, Buffer>();
  const failures = [];
  for (const { typed, javascript } of workloads) {
    const expected = "bench" in javascript
      ? readFileSync(join(ROOT, javascript.bench), "utf8")
      : octane.get(javascript.octane)!.toString();
    const stripped = stripTypeScriptTypes(readFileSync(join(ROOT, typed), "utf8"));
    const [a, b] = [normalize(stripped), normalize(expected)];
    if (a === b) continue;
    let at = 0;
    while (a[at] === b[at]) at++;
    const source = "bench" in javascript ? javascript.bench : `octane/${javascript.octane}`;
    failures.push(`${typed}: stripped source differs from ${source} at ` +
      `${JSON.stringify(a.slice(Math.max(0, at - 40), at + 40))} vs ${JSON.stringify(b.slice(Math.max(0, at - 40), at + 40))}`);
  }
  return failures;
}

if (import.meta.main) {
  const failures = await checkTypedWorkloads();
  for (const failure of failures) console.error(failure);
  if (failures.length) process.exit(1);
  console.log(`${typedWorkloads.length} typed workloads strip to their JavaScript`);
}
