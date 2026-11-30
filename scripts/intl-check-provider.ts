import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { rmSync, mkdtempSync } from "node:fs";
import { basename, join, resolve } from "node:path";

import { assembleIcuData, dataFile } from "./intl-oracle-data.ts";
import { ROOT } from "./lib.ts";

const [, , directory, bundle, locales, ...extra] = process.argv;
if (!directory || (bundle && (![dataFile, "icudt78.o"].includes(basename(bundle)) || !locales)) || extra.length > 0) {
  throw new Error("usage: mise run intl:check-provider -- <provider-directory> [<profile-data> <locale-list|--all-adapters|--date-only|--collator-only>]");
}

const dateOnly = locales === "--date-only";
const collatorOnly = locales === "--collator-only";
const numberOnly = Boolean(bundle && locales !== "--all-adapters" && !dateOnly && !collatorOnly);
const allServices = !numberOnly && !dateOnly && !collatorOnly;
const provider = resolve(directory);
const work = mkdtempSync(join(provider, ".check-"));
try {
  const executable = join(work, "provider-check");
  const library = join(provider, "lib");
  let data = join(library, "icudt78.o");
  if (bundle && basename(bundle) === dataFile) {
    data = join(work, "icudt78.o");
    assembleIcuData(resolve(bundle), data);
  } else if (bundle) {
    data = resolve(bundle);
  }
  execFileSync(process.env.CC ?? "cc", [
    "-DU_STATIC_IMPLEMENTATION", "-I", join(provider, "include"),
    join(ROOT, "tests/intl/provider.c"), "-Wl,--gc-sections",
    join(library, "libtsllvmicu.a"), join(library, "libicui18n.a"), join(library, "libicuuc.a"), data,
    "-lstdc++", "-lm", "-pthread", "-o", executable,
  ], { stdio: "inherit" });

  const { icu, cldr, unicode, tz } = process.versions;
  const expected = [icu, cldr, unicode];
  if (allServices || dateOnly) expected.push(tz);
  const localesToCheck = numberOnly && locales ? Intl.getCanonicalLocales(locales.split(","))
    : allServices ? ["en-US", "de-DE", "en-IN", "ar-EG"] : [];
  for (const locale of localesToCheck) {
    const formatter = new Intl.NumberFormat(locale);
    for (const number of [1234567.8915, -0, NaN, Infinity, "900719925474099312345.1295"]) {
      expected.push(formatter.format(number));
    }
  }
  if (allServices || dateOnly) {
    const date = { year: "numeric", month: "numeric", day: "numeric" } as const;
    const time = { hour: "numeric", minute: "numeric", second: "numeric", hour12: false } as const;
    expected.push(
      new Intl.DateTimeFormat("en-US", { ...date, timeZone: "UTC" }).format(-14830992000000),
      new Intl.DateTimeFormat("en-GB", { ...date, ...time, timeZone: "America/New_York" }).format(1710055800000),
    );
  }
  if (allServices || collatorOnly) {
    const collator = new Intl.Collator("sv-SE", {
      sensitivity: "base", numeric: true, ignorePunctuation: true,
    });
    for (const [left, right] of [["ä", "z"], ["fil-2", "fil 10"], ["Ä", "ä"], ["abc\0x", "abc\0y"]]) {
      expected.push(String(Math.sign(collator.compare(left!, right!))));
    }
  }
  if (allServices) {
    expected.push(
      new Intl.NumberFormat(["zz", "en-Latn-XY-u-nu-arab"]).resolvedOptions().locale,
      new Intl.NumberFormat("en-US-x-u-nu-arab").resolvedOptions().locale,
    );
  }
  const tags = [
    "en", "fr-Latn-FR", "es-419", "de-de-t-en-us", "en-u-ca-ca", "az-u-kf-upper-ca-islamicc",
    "en-0-an", "en-1234", "en-x-a-u-ca", "en-t-m0-ungegn-m0-foo",
    "sh-RS", "hy-SU", "mo-MD", "iw-IL", "ja-Latn-hepburn-heploc",
    "en-aaaaaa-AAAAAA", "en-u-12", "en-GB-oed", "i-klingon", "zh-cmn", "root",
    "en--US", "en-", "en-u", "en-x", "en-u-aa-u-ab", "en-𝒰𝒮", "en-t-en-US-US", "en-t-m0",
  ];
  for (const tag of allServices ? tags : []) {
    try {
      expected.push(Intl.getCanonicalLocales(tag)[0]!);
    } catch (error) {
      assert(error instanceof RangeError);
      expected.push("invalid");
    }
  }
  const args = numberOnly ? ["--number-data", ...localesToCheck]
    : dateOnly ? ["--date-only"]
    : collatorOnly ? ["--collator-only"]
    : tags;
  assert.deepEqual(execFileSync(executable, args), Buffer.from(expected.join("\n") + "\n"));
  console.log("Static ICU provider output matches Node for the selected probes");
} finally {
  rmSync(work, { recursive: true, force: true });
}
