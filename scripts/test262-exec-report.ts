import { categories, type Result } from "./test262-exec-case.ts";

export type CaseResult = Result & {
  id: string;
  compileMs?: number;
  opt?: string;
  phase?: "compile" | "runtime";
};
type Totals = Record<Result["category"], number>;

function count(results: CaseResult[]): Totals {
  const totals = Object.fromEntries(categories.map((category) => [category, 0])) as Totals;
  for (const { category } of results) totals[category]++;
  return totals;
}

export function summarize(results: CaseResult[], regressions: string[], revision: string, scope: string) {
  const directories = Map.groupBy(results, ({ id }) => id.split("/")[0]!);
  const byDirectory = Object.fromEntries([...directories].map(([dir, cases]) => [dir, count(cases)]));
  const unsupported = new Map<string, string[]>();
  const passes = [];
  const issues = [];
  for (const result of results) {
    if (result.category === "compile-unsupported") {
      const construct = result.detail!;
      const variants = unsupported.get(construct);
      if (variants) variants.push(result.id);
      else unsupported.set(construct, [result.id]);
    } else if (result.category === "pass") {
      passes.push(result.id);
    } else {
      const { id, category, detail, phase } = result;
      issues.push({ id, category, phase, detail: detail?.slice(0, 500) });
    }
  }
  const unsupportedConstructs = [...unsupported]
    .map(([construct, variants]) => ({ construct, count: variants.length, variants }))
    .sort((a, b) => b.count - a.count || a.construct.localeCompare(b.construct));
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
