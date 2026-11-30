import { categories, type Result } from "./test262-exec-case.ts";

export type CaseResult = Result & { id: string; compileMs?: number; opt?: string };
type Totals = Record<Result["category"], number>;

function count(results: CaseResult[]): Totals {
  const totals = Object.fromEntries(categories.map((category) => [category, 0])) as Totals;
  for (const { category } of results) totals[category]++;
  return totals;
}

export function summarize(results: CaseResult[], regressions: string[], revision: string, scope: string) {
  const directories = Map.groupBy(results, ({ id }) => id.split("/")[0]!);
  const byDirectory = Object.fromEntries([...directories].map(([dir, cases]) => [dir, count(cases)]));
  const unsupported = new Map<string, number>();
  const passes = [];
  const issues = [];
  for (const result of results) {
    if (result.category === "compile-unsupported") {
      const construct = result.detail!;
      unsupported.set(construct, (unsupported.get(construct) ?? 0) + 1);
    } else if (result.category === "pass") {
      passes.push(result.id);
    } else {
      const { id, category, detail } = result;
      issues.push({ id, category, detail: detail?.slice(0, 500) });
    }
  }
  const unsupportedConstructs = [...unsupported].sort(([a, n], [b, m]) => m - n || a.localeCompare(b))
    .map(([construct, count]) => ({ construct, count }));
  const compileTimings = results.flatMap(({ id, compileMs, opt }) =>
    compileMs === undefined ? [] : [{ id, opt, compileMs }]);
  return { revision, scope, total: results.length, totals: count(results), byDirectory, unsupportedConstructs, regressions, passes, issues, compileTimings };
}

export function markdown(report: ReturnType<typeof summarize>): string {
  const row = (label: string, totals: Totals) => `| ${label} | ${categories.map((c) => totals[c]).join(" | ")} |`;
  return [
    "# Test262 execution",
    "",
    `Revision \`${report.revision}\`. ${report.scope}. ${report.total} variants, ${report.regressions.length} baseline regressions.`,
    "",
    `| Directory | ${categories.join(" | ")} |`,
    `| --- | ${categories.map(() => "---:").join(" | ")} |`,
    row("**Total**", report.totals),
    ...Object.entries(report.byDirectory).map(([dir, totals]) => row(dir, totals)),
    "",
    "## Most frequent unsupported constructs",
    "",
    "| Construct | Variants |",
    "| --- | ---: |",
    ...report.unsupportedConstructs.slice(0, 20).map(({ construct, count }) =>
      `| ${construct.replaceAll("|", "\\|")} | ${count} |`),
    "",
  ].join("\n");
}
