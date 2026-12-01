// Prepare an ICU service data package from the verified Node data.
// The locale list is the public selection. Resources pulled in by ICU's
// dependency check provide internal fallback data for that selection.
import { spawnSync, execFileSync } from "node:child_process";
import { mkdirSync, mkdtempSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { basename, dirname, join, resolve } from "node:path";

import { assembleIcuData, dataFile, extractOracleData } from "./intl-oracle-data.ts";

const commonAliases = ["metadata", "langInfo", "keyTypeData", "supplementalData", "timezoneTypes"];
const formatDefaults = ["numberingSystems"];
const services = {
  number: {
    trees: [".", "curr", "unit", "rbnf"],
    common: [
      ...formatDefaults, "units", "grammaticalFeatures", "plurals", "pluralRanges", "currencyNumericCodes",
    ],
    available: (tag: string) => Intl.NumberFormat.supportedLocalesOf(tag, { localeMatcher: "lookup" }),
  },
  date: {
    trees: [".", "zone", "curr", "rbnf"],
    common: [...formatDefaults, "dayPeriods", "metaZones", "zoneinfo64", "windowsZones"],
    available: (tag: string) => Intl.DateTimeFormat.supportedLocalesOf(tag, { localeMatcher: "lookup" }),
  },
  locale: {
    trees: [],
    common: [],
    available: (tag: string) => Intl.getCanonicalLocales(tag),
  },
  "locale-week": {
    trees: [],
    common: ["root", "pool"],
    available: (tag: string) => Intl.getCanonicalLocales(tag),
  },
  collator: {
    trees: ["coll"],
    common: [],
    available: (tag: string) => Intl.Collator.supportedLocalesOf(tag, { localeMatcher: "lookup" }),
  },
  segmenter: {
    trees: ["brkitr"],
    common: [],
    available: (tag: string) => Intl.Segmenter.supportedLocalesOf(tag, { localeMatcher: "lookup" }),
  },
  display: {
    trees: [".", "lang", "region", "curr", "rbnf"],
    common: [...formatDefaults, "dayPeriods", "currencyNumericCodes"],
    available: (tag: string) => Intl.DisplayNames.supportedLocalesOf(tag, { localeMatcher: "lookup" }),
  },
} as const;
type Service = keyof typeof services;
const sharedTreeData = new Set(["root", "pool", "res_index"]);
const localeName = /^[a-z]{2,3}(?:_[A-Za-z0-9]*)*$/;

const localeProfileServices = {
  number: { tree: ".", constructor: Intl.NumberFormat },
  collator: { tree: "coll", constructor: Intl.Collator },
  date: { tree: ".", constructor: Intl.DateTimeFormat },
  list: { tree: ".", constructor: Intl.ListFormat },
  plural: { tree: ".", constructor: Intl.PluralRules },
  segmenter: { tree: ".", constructor: Intl.Segmenter },
  display: { tree: ".", constructor: Intl.DisplayNames },
} as const;
type LocaleProfileService = keyof typeof localeProfileServices;

function advertisedLocales(resources: Set<string>, service: LocaleProfileService): string[] {
  const { tree, constructor } = localeProfileServices[service];
  const candidates = new Set<string>();
  for (const resource of resources) {
    if (dirname(resource) !== tree || !resource.endsWith(".res")) continue;
    const name = basename(resource, ".res");
    if (!localeName.test(name)) continue;
    try {
      const locale = new Intl.Locale(name.replaceAll("_", "-"));
      candidates.add(locale.baseName);
      if (locale.script && locale.region) candidates.add(`${locale.language}-${locale.region}`);
    } catch {
      // Some ICU-internal bundle names are outside Unicode locale syntax.
    }
  }
  return [...candidates].filter((tag) => {
    const options = { localeMatcher: "lookup" } as const;
    if (constructor.supportedLocalesOf(tag, options).length === 0) return false;
    const formatter = constructor === Intl.DisplayNames
      ? new constructor(tag, { ...options, type: "dateTimeField" })
      : new constructor(tag, options);
    return formatter.resolvedOptions().locale === tag;
  }).sort();
}

function localeBases(locales: string[], selected: Service[]): Set<string> {
  const result = new Set<string>();
  for (const tag of locales) {
    const locale = new Intl.Locale(tag);
    if (locale.baseName !== tag) {
      throw new Error(`locale profile expects a base language tag, got ${tag}`);
    }
    for (const service of selected) {
      if (services[service].available(tag).length === 0) {
        throw new Error(`${service} has no locale data for ${tag}`);
      }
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

function included(name: string, common: Set<string>, trees: Set<string>, bases: Set<string> | undefined): boolean {
  const tree = dirname(name);
  if ((trees.has("coll") || trees.has("brkitr")) && name === "nfkc.nrm") return true;
  if (trees.has("coll") && name === "coll/ucadata.icu") return true;
  // ICU's CJK dictionary engine loads Japanese phrase parameters for all locales.
  if (trees.has("brkitr") && tree === "brkitr" &&
      (name.endsWith(".brk") || name.endsWith(".dict") || name === "brkitr/ja.res")) return true;
  if (!name.endsWith(".res")) return false;
  const file = basename(name, ".res");
  if (tree === "." && common.has(file)) return true;
  if (!trees.has(tree)) return false;
  if (sharedTreeData.has(file) || (tree === "curr" && file === "supplementalData")) return true;
  if (!bases) return localeName.test(file);
  // Legacy double-underscore tailoring IDs can be loaded by ICU when a
  // Unicode extension selects a non-default collation for this language.
  return bases.has(file) || (tree === "coll" && file.includes("__") && bases.has(file.split("__")[0]!));
}

function build(output: string, locales: string[] | undefined, selectedServices: Service[]): void {
  const work = mkdtempSync(join(dirname(output), ".intl-service-"));
  try {
    const bundle = join(work, dataFile);
    extractOracleData(bundle);
    const available = new Set(execFileSync("icupkg", ["-l", bundle], { encoding: "utf8" })
      .trimEnd().split("\n"));
    const bases = locales && localeBases(locales, selectedServices);
    const common = new Set([...commonAliases, ...selectedServices.flatMap((service) => services[service].common)]);
    const trees = new Set<string>(selectedServices.flatMap((service) => services[service].trees));
    const selected = new Set([...available].filter((name) => included(name, common, trees, bases)));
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

    if (basename(output) === "icudt78.o") {
      const object = join(work, "icudt78.o");
      const profileServices = Object.keys(localeProfileServices) as LocaleProfileService[];
      const profiles = profileServices.filter((service) =>
        selectedServices.includes(service === "list" || service === "plural" ? "number" : service) ||
        (service === "date" && selectedServices.includes("number"))
      ).map((service) => ({
        service, full: locales === undefined,
        tags: locales
          ? service === "plural"
            ? [...new Set(locales.map((tag) =>
              Intl.PluralRules.supportedLocalesOf(tag, { localeMatcher: "lookup" }).length
                ? new Intl.PluralRules(tag, { localeMatcher: "lookup" }).resolvedOptions().locale
                : "en"))].sort()
            : [...locales].sort()
          : advertisedLocales(available, service),
      }));
      assembleIcuData(result, object, profiles);
      renameSync(object, output);
    } else {
      renameSync(result, output);
    }
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}

const [, , output, rawLocales = "all", requestedServices = "number", ...extra] = process.argv;
if (!output || ![dataFile, "icudt78.o"].includes(basename(output)) || extra.length > 0) {
  throw new Error(`usage: mise run intl:service-data -- <directory>/${dataFile}|icudt78.o [all|en-US,de-DE] [number,date,collator,segmenter,display,locale,locale-week]`);
}
const locales = rawLocales === "all" ? undefined : Intl.getCanonicalLocales(rawLocales.split(","));
const selectedServices = [...new Set(requestedServices.split(","))].map((name) => {
  if (!Object.hasOwn(services, name)) throw new Error(`unknown Intl service: ${name}`);
  return name as Service;
});
build(resolve(output), locales, selectedServices);
