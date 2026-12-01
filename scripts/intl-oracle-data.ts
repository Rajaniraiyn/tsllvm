// Extract the common-data input for a native ICU provider from the pinned
// Linux Node distribution. The generated program does not depend on Node.
import { execFileSync } from "node:child_process";
import { createHash, randomUUID } from "node:crypto";
import { closeSync, openSync, readSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { endianness } from "node:os";
import { basename, dirname } from "node:path";

const version = "26.13.1";
export const dataFile = "icudt78l.dat";
const dataSize = 33_107_952;
const digest = "f294f56707f4bbbc669d291ff537f632eb8d363a8ea60b70b091cdf273ea0499";

export function oracleDataOffset(elf: string): number {
  const symbol = elf.match(
    /^\s*\d+:\s+([\da-f]+)\s+(0x[\da-f]+|\d+)\s+OBJECT\s+GLOBAL\s+DEFAULT\s+\d+\s+icudt78_dat\s*$/m,
  );
  if (!symbol || Number(symbol[2]) !== dataSize) {
    throw new Error("Node executable does not export the pinned full ICU data object");
  }

  const address = Number.parseInt(symbol[1]!, 16);
  const segments = elf.matchAll(/^\s+LOAD\s+(0x[\da-f]+)\s+(0x[\da-f]+)\s+0x[\da-f]+\s+(0x[\da-f]+)/gm);
  for (const [, rawOffset, rawAddress, rawSize] of segments) {
    const offset = Number(rawOffset);
    const start = Number(rawAddress);
    const size = Number(rawSize);
    if (address >= start && address + dataSize <= start + size) {
      return offset + address - start;
    }
  }
  throw new Error("Node ICU data object is outside its file-backed ELF segments");
}

export function requirePinnedOracle(): void {
  if (process.platform !== "linux" || process.arch !== "x64" || endianness() !== "LE" ||
      process.versions.node !== version || process.versions.icu !== "78.3" ||
      process.versions.cldr !== "48.0" || process.versions.unicode !== "17.0" || process.versions.tz !== "2026e") {
    throw new Error(`use the pinned official Linux x64 Node ${version} with bundled ICU data`);
  }
}

export function extractOracleData(output: string): void {
  requirePinnedOracle();
  if (basename(output) !== dataFile) {
    throw new Error(`output file must be named ${dataFile} for ICU common-data tools`);
  }

  const headers = execFileSync(
    "readelf", ["--wide", "--dyn-syms", "--program-headers", process.execPath],
    { encoding: "utf8", maxBuffer: 16 * 1024 * 1024 },
  );
  const offset = oracleDataOffset(headers);
  const data = Buffer.alloc(dataSize);
  const node = openSync(process.execPath, "r");
  try {
    let read = 0;
    while (read < data.length) {
      const count = readSync(node, data, read, data.length - read, offset + read);
      if (count === 0) throw new Error("Node ICU data object ended before its reported size");
      read += count;
    }
  } finally {
    closeSync(node);
  }

  if (createHash("sha256").update(data).digest("hex") !== digest) {
    throw new Error("Node ICU common-data digest does not match the oracle pin");
  }
  const temporary = `${output}.${randomUUID()}.tmp`;
  writeFileSync(temporary, data, { flag: "wx" });
  try {
    renameSync(temporary, output);
  } finally {
    rmSync(temporary, { force: true });
  }
}

export function assembleIcuData(
  bundle: string,
  object: string,
  localeProfiles: ReadonlyArray<{ service: "number" | "collator" | "date" | "list" | "plural"; full: boolean; tags: string[] }> = [],
): void {
  const locales = localeProfiles.flatMap(({ service, full, tags }) => {
    const symbol = `tsllvm_icu_${service}_locale_profile`;
    return [
      `.section .rodata.${symbol},"a",@progbits`,
      `.globl ${symbol}`,
      `.type ${symbol},@object`,
      `${symbol}:`,
      `.byte ${full ? 1 : 0}`,
      ...tags.map((tag) => `.asciz ${JSON.stringify(tag)}`),
      ".byte 0",
      `.size ${symbol}, .-${symbol}`,
    ];
  }).join("\n");
  const assembly = `
.section .rodata.icudt78_dat,"a",@progbits
.balign 16
.globl icudt78_dat
.type icudt78_dat,@object
icudt78_dat:
.incbin "${dataFile}"
.size icudt78_dat, .-icudt78_dat
${locales}
.section .note.GNU-stack,"",@progbits
`;
  execFileSync(process.env.CC ?? "cc", ["-c", "-x", "assembler", "-o", object, "-"], {
    cwd: dirname(bundle),
    input: assembly,
    stdio: ["pipe", "inherit", "inherit"],
  });
}

if (import.meta.main) {
  const [, , output, ...extra] = process.argv;
  if (!output || extra.length > 0) {
    throw new Error(`usage: mise run intl:oracle-data -- <directory>/${dataFile}`);
  }
  extractOracleData(output);
}
