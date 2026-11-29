// test262 frontmatter: the fields the runner needs.

export interface Meta {
  flags: Set<string>;
  negativePhase?: string;
}

/** Parse the frontmatter fields this runner needs. */
export function parseMeta(src: string): Meta {
  const meta: Meta = { flags: new Set() };
  const m = /\/\*---([\s\S]*?)---\*\//.exec(src);
  if (!m) return meta;
  let key = "";
  for (const raw of m[1]!.split("\n")) {
    const line = raw.trim();
    if (!line || line.startsWith("#")) continue;
    if (!/^\s/.test(raw)) {
      const kv = /^([A-Za-z_]+):\s*(.*)$/.exec(line);
      key = kv?.[1] ?? "";
      if (key === "flags" && kv![2]!.startsWith("["))
        for (const f of kv![2]!.slice(1, -1).split(",")) if (f.trim()) meta.flags.add(f.trim());
    } else if (key === "flags" && line.startsWith("- ")) {
      meta.flags.add(line.slice(2).trim());
    } else if (key === "negative" && line.startsWith("phase:")) {
      meta.negativePhase = line.slice(6).trim();
    }
  }
  return meta;
}
