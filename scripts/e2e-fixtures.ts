import { readdirSync, statSync } from "node:fs";
import { join } from "node:path";

const extension = /\.(?:[cm]?js|[cm]?ts)$/;
const main = /^main\.(?:[cm]?js|[cm]?ts)$/;

export function fixtureEntries(path: string): string[] {
  if (!statSync(path).isDirectory()) return [path];
  const children = readdirSync(path, { withFileTypes: true });
  const entries = children.filter((child) => child.isFile() && main.test(child.name));
  if (entries.length > 1) throw new Error(`difftest: expected one main entry in ${path}`);
  if (entries.length === 1) return [join(path, entries[0]!.name)];
  return children.flatMap((child) => {
    const file = join(path, child.name);
    if (child.isDirectory() && !child.name.startsWith("_"))
      return fixtureEntries(file);
    return child.isFile() && extension.test(child.name) ? [file] : [];
  }).sort();
}
