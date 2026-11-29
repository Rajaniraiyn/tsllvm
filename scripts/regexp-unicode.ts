// Generate the compiler's Unicode sets and the runtime's Canonicalize tables.
// Checked-in output keeps normal builds independent of the network.
import { createHash } from "node:crypto";
import { execFileSync } from "node:child_process";
import { mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { pathToFileURL } from "node:url";

const archives = {
  unicode: [
    "https://registry.npmjs.org/@unicode/unicode-17.0.0/-/unicode-17.0.0-2.1.0.tgz",
    "be29f8b74b61aa4cb5e2d2de7bbc7d74041136809509241335c9b872c372287e5c6c0d1fa6a2d0f1326f398c8715b603c114e780de9cbab97601ef7e623263b4",
  ],
  properties: [
    "https://registry.npmjs.org/unicode-property-aliases-ecmascript/-/unicode-property-aliases-ecmascript-3.0.0.tgz",
    "7e4cf504f9dad8353170800dc5e8a29a0dcae169b5e70d8d2fb76a1c29b825bb24e62f88a02161749c26c9df943d8b0380973658111b841049b425ac46c8a87a",
  ],
  values: [
    "https://registry.npmjs.org/unicode-property-value-aliases-ecmascript/-/unicode-property-value-aliases-ecmascript-3.0.0.tgz",
    "4dda30d981dd11fac08fbea29485e133e542aedddf206a468e4f686c1a384a28cea3cf9e1c55a9379b545b599b3a60fad1fb3fcacb8b2d67206e381230b3daa6",
  ],
};

const temporary = mkdtempSync(join(tmpdir(), "tsllvm-unicode-"));
const crate = new URL("../crates/tsllvm/src/codegen/regexp/", import.meta.url);

async function fetchChecked(url: string, algorithm: string, digest: string) {
  const response = await fetch(url);
  if (!response.ok) throw new Error(`${url} returned ${response.status}`);
  const bytes = Buffer.from(await response.arrayBuffer());
  if (createHash(algorithm).update(bytes).digest("hex") !== digest)
    throw new Error(`Checksum mismatch for ${url}`);
  return bytes;
}

async function archive(name: string, [url, digest]: string[]) {
  const data = await fetchChecked(url, "sha512", digest);
  const dest = join(temporary, name);
  mkdirSync(dest);
  execFileSync("tar", ["-xz", "-C", dest], { input: data });
  return join(dest, "package");
}

async function load<T>(root: string, file: string): Promise<T> {
  const module = await import(pathToFileURL(join(root, file)).href);
  return module.default;
}

type Range = { begin: number; end: number };

async function generateProperties() {
  const [unicode, propertyAlias, valueAlias] = await Promise.all(
    Object.entries(archives).map(([name, source]) => archive(name, source)),
  );
  const properties = await load<Map<string, string>>(propertyAlias, "index.mjs");
  const values = await load<Map<string, Map<string, string>>>(valueAlias, "index.mjs");
  const groups = ["General_Category", "Script", "Script_Extensions", "Binary_Property", "Sequence_Property"];
  const index: string[] = [];
  const tables: Buffer[] = [];
  let offset = 0;
  for (const group of groups) {
    for (const name of readdirSync(join(unicode, group), { withFileTypes: true }).filter((entry) => entry.isDirectory()).map((entry) => entry.name).sort()) {
      if (group === "Sequence_Property" && name === "Emoji_Test") continue;
      const ranges = group === "Sequence_Property" ? [] :
        await load<Range[]>(unicode, `${group}/${name}/ranges.mjs`);
      const words = group === "Sequence_Property" ?
        await load<string[]>(unicode, `${group}/${name}/index.mjs`) : [];
      const sequence = words.flatMap((word) => {
        const points = [...word].map((point) => point.codePointAt(0)!);
        return [points.length, ...points];
      });
      const table = [ranges.length, ...ranges.flatMap(({ begin, end }) => [begin, end - 1]), ...sequence];
      const buffer = Buffer.alloc(table.length * 4);
      table.forEach((value, i) => buffer.writeUInt32LE(value, i * 4));
      tables.push(buffer);
      const key = group === "Binary_Property" || group === "Sequence_Property" ? name : `${group}=${name}`;
      index.push(`${key}\t${offset}\t${buffer.length}`);
      offset += buffer.length;
    }
  }
  writeFileSync(new URL("properties.bin", crate), Buffer.concat(tables));
  writeFileSync(new URL("properties.tsv", crate), index.join("\n") + "\n");
  const aliases = [...properties].map(([alias, canonical]) => `${alias}\t${canonical}`);
  for (const [group, mapping] of values) {
    if (!groups.includes(group)) continue;
    for (const [alias, canonical] of mapping) aliases.push(`${group}=${alias}\t${canonical}`);
  }
  writeFileSync(new URL("aliases.tsv", crate), aliases.join("\n") + "\n");
}

async function generateCase() {
  const ucd = "https://www.unicode.org/Public/17.0.0/ucd/";
  const [folding, records, special] = await Promise.all([
    fetchChecked(ucd + "CaseFolding.txt", "sha256", "ff8d8fefbf123574205085d6714c36149eb946d717a0c585c27f0f4ef58c4183"),
    fetchChecked(ucd + "UnicodeData.txt", "sha256", "2e1efc1dcb59c575eedf5ccae60f95229f706ee6d031835247d843c11d96470c"),
    fetchChecked(ucd + "SpecialCasing.txt", "sha256", "efc25faf19de21b92c1194c111c932e03d2a5eaf18194e33f1156e96de4c9588"),
  ]);
  const simple = new Map<number, number>();
  const legacy = new Map<number, number>();
  for (const line of folding.toString().split("\n")) {
    const [point, type, mapped] = line.split("; ");
    if (type === "C" || type === "S") simple.set(parseInt(point, 16), parseInt(mapped, 16));
  }
  function uppercase(point: string, mapped: string) {
    const source = parseInt(point, 16);
    const target = parseInt(mapped, 16);
    if (source > 0xffff) return;
    legacy.delete(source);
    if (mapped && !mapped.includes(" ") && source !== target && (source < 128 || target >= 128))
      legacy.set(source, target);
  }
  for (const line of records.toString().trimEnd().split("\n")) {
    const fields = line.split(";");
    uppercase(fields[0], fields[12]);
  }
  for (const line of special.toString().split("\n")) {
    const fields = line.split("#")[0].trim().split(";").map((field) => field.trim());
    if (fields.length === 5 && !fields[4]) uppercase(fields[0], fields[3]);
  }
  const header = ["// Generated by mise run regexp:unicode from Unicode 17.0.0."];
  const binary: Buffer[] = [];
  for (const [name, pairs] of [["legacy", legacy], ["unicode", simple]] as const) {
    const sorted = [...pairs].sort(([a], [b]) => a - b);
    header.push(`static const uint32_t rx_case_${name}[][2] = {`);
    const buffer = Buffer.alloc((1 + sorted.length * 2) * 4);
    buffer.writeUInt32LE(sorted.length);
    for (const [i, [a, b]] of sorted.entries()) {
      header.push(`    {0x${a.toString(16)}, 0x${b.toString(16)}},`);
      buffer.writeUInt32LE(a, 4 + i * 8);
      buffer.writeUInt32LE(b, 8 + i * 8);
    }
    binary.push(buffer);
    header.push("};");
  }
  writeFileSync(new URL("case.bin", crate), Buffer.concat(binary));
  writeFileSync(new URL("../runtime/tsllvm_regexp_case.inc", import.meta.url), header.join("\n") + "\n");
}

try {
  await Promise.all([generateProperties(), generateCase()]);
} finally {
  rmSync(temporary, { recursive: true, force: true });
}
