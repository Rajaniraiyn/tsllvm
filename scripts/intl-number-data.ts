// Prepare a NumberFormat-only ICU package from the verified Node data.
// The locale list is the public selection. Resources pulled in by ICU's
// dependency check provide internal fallback data for that selection.
import { spawnSync, execFileSync } from "node:child_process";
import { mkdirSync, mkdtempSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { basename, dirname, join, resolve } from "node:path";

import { dataFile, extractOracleData } from "./intl-oracle-data.ts";

const commonNumberData = new Set([
  "metadata", "likelySubtags", "keyTypeData", "numberingSystems", "supplementalData",
  "units", "plurals", "pluralRanges", "currencyNumericCodes",
]);
const sharedTreeData = new Set(["root", "pool", "res_index"]);
const trees = new Set(["curr", "unit", "rbnf"]);
const localeName = /^[a-z]{2,3}(?:_[A-Za-z0-9]+)*$/;

function localeBases(locales: string[]): Set<string> {
  const result = new Set<string>();
  for (const tag of locales) {
    const locale = new Intl.Locale(tag);
    if (locale.baseName !== tag) {
      throw new Error(`locale profile expects a base language tag, got ${tag}`);
    }
    if (Intl.NumberFormat.supportedLocalesOf(tag, { localeMatcher: "lookup" }).length === 0) {
      throw new Error(`NumberFormat has no locale data for ${tag}`);
    }
    for (const base of [locale.baseName, locale.maximize().baseName]) {
      const parts = base.split("-");
      while (parts.length) {
        result.add(parts.join("_"));
        parts.pop();
      }
    }
  }
  return result;
}

function forNumber(name: string, bases: Set<string> | undefined): boolean {
  if (!name.endsWith(".res")) return false;
  const file = basename(name, ".res");
  const tree = dirname(name);
  if (tree === "." && commonNumberData.has(file)) return true;
  if (tree !== "." && !trees.has(tree)) return false;
  return sharedTreeData.has(file) || (bases ? bases.has(file) : localeName.test(file));
}

function build(output: string, locales: string[] | undefined): void {
  const work = mkdtempSync(join(dirname(output), ".intl-number-"));
  try {
    const bundle = join(work, dataFile);
    extractOracleData(bundle);
    const available = new Set(execFileSync("icupkg", ["-l", bundle], { encoding: "utf8" })
      .trimEnd().split("\n"));
    const bases = locales && localeBases(locales);
    const selected = new Set([...available].filter((name) => forNumber(name, bases)));
    const items = join(work, "items");
    mkdirSync(items);
    execFileSync("icupkg", ["-x", "*", "-d", items, bundle]);

    const itemList = join(work, "items.txt");
    const result = join(work, "result", dataFile);
    mkdirSync(dirname(result));
    while (true) {
      writeFileSync(itemList, [...selected].sort().join("\n") + "\n");
      const packed = spawnSync("icupkg", [
        "--toc_prefix", "icudt78l", "-s", items, "-a", itemList, "new", result,
      ], { encoding: "utf8" });
      if (packed.error) throw packed.error;
      if (packed.status === 0) break;
      const count = selected.size;
      for (const match of packed.stderr.matchAll(/^Item \S+ depends on missing item (\S+)$/gm)) {
        if (available.has(match[1]!)) selected.add(match[1]!);
      }
      if (count === selected.size) throw new Error(`ICU packaging failed\n${packed.stderr}`);
    }

    renameSync(result, output);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}

const [, , output, rawLocales = "all", ...extra] = process.argv;
if (!output || basename(output) !== dataFile || extra.length > 0) {
  throw new Error(`usage: mise run intl:number-data -- <directory>/${dataFile} [all|en-US,de-DE]`);
}
const locales = rawLocales === "all" ? undefined : Intl.getCanonicalLocales(rawLocales.split(","));
build(resolve(output), locales);
