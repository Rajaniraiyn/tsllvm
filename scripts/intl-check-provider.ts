import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { rmSync, mkdtempSync } from "node:fs";
import { join, resolve } from "node:path";

import { ROOT } from "./lib.ts";

const [, , directory, ...extra] = process.argv;
if (!directory || extra.length > 0) {
  throw new Error("usage: mise run intl:check-provider -- <provider-directory>");
}

const provider = resolve(directory);
const work = mkdtempSync(join(provider, ".check-"));
try {
  const executable = join(work, "provider-check");
  const library = join(provider, "lib");
  execFileSync(process.env.CC ?? "cc", [
    "-DU_STATIC_IMPLEMENTATION", "-I", join(provider, "include"),
    "-I", join(ROOT, "runtime"), join(ROOT, "tests/intl/provider.c"),
    join(ROOT, "runtime/tsllvm_icu_number.c"),
    join(ROOT, "runtime/tsllvm_intl_locale_tag.c"), "-Wl,--gc-sections",
    join(library, "libicui18n.a"), join(library, "libicuuc.a"), join(library, "icudt78.o"),
    "-lstdc++", "-lm", "-pthread", "-o", executable,
  ], { stdio: "inherit" });

  const { icu, cldr, unicode, tz } = process.versions;
  const expected = [icu, cldr, unicode, tz];
  for (const locale of ["en-US", "de-DE", "en-IN", "ar-EG"]) {
    const formatter = new Intl.NumberFormat(locale);
    for (const number of [1234567.8915, -0, NaN, Infinity, "900719925474099312345.1295"]) {
      expected.push(formatter.format(number));
    }
  }
  const tags = [
    "en", "fr-Latn-FR", "es-419", "de-de-t-en-us", "en-u-ca-ca", "az-u-kf-upper-ca-islamicc",
    "en-0-an", "en-1234", "en-x-a-u-ca", "en-t-m0-ungegn-m0-foo",
    "en-aaaaaa-AAAAAA", "en-u-12", "en-GB-oed", "i-klingon", "zh-cmn", "root",
    "en--US", "en-", "en-u", "en-x", "en-u-aa-u-ab", "en-𝒰𝒮", "en-t-en-US-US", "en-t-m0",
  ];
  for (const tag of tags) {
    try {
      Intl.getCanonicalLocales(tag);
      expected.push("valid");
    } catch (error) {
      assert(error instanceof RangeError);
      expected.push("invalid");
    }
  }
  assert.deepEqual(execFileSync(executable, tags), Buffer.from(expected.join("\n") + "\n"));
  console.log("Static ICU version, tzdata, decimal output and locale tag validation match Node");
} finally {
  rmSync(work, { recursive: true, force: true });
}
