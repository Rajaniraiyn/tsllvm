import { readdirSync, statSync } from "node:fs";
import { join } from "node:path";

const extension = /\.(?:[cm]?js|[cm]?ts)$/;
const main = /^main\.(?:[cm]?js|[cm]?ts)$/;

// Fixtures live in per-feature directories; the root holds only directories so
// every fixture has a home that FileCheck and the fuzzer reducer can find.
export function fixtureEntries(path: string, root = false): string[] {
  if (!statSync(path).isDirectory()) return [path];
  const children = readdirSync(path, { withFileTypes: true });
  const entries = children.filter((child) => child.isFile() && main.test(child.name));
  if (entries.length > 1) throw new Error(`difftest: expected one main entry in ${path}`);
  if (entries.length === 1) return [join(path, entries[0]!.name)];
  if (root) {
    const stray = children.filter((child) => child.isFile() && extension.test(child.name)).map((child) => child.name);
    if (stray.length) throw new Error(`difftest: move ${stray.join(", ")} into a feature directory under ${path}`);
  }
  return children.flatMap((child) => {
    const file = join(path, child.name);
    if (child.isDirectory() && !child.name.startsWith("_"))
      return fixtureEntries(file);
    return child.isFile() && extension.test(child.name) ? [file] : [];
  }).sort();
}
