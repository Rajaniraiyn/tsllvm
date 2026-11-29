// test262 frontmatter: the fields the runner needs.

export interface Meta {
  flags: Set<string>;
  includes: string[];
  negativePhase?: string;
  negativeType?: string;
}

/** Parse the frontmatter fields this runner needs. */
export function parseMeta(src: string): Meta {
  const meta: Meta = { flags: new Set(), includes: [] };
  const m = /\/\*---([\s\S]*?)---\*\//.exec(src);
  if (!m) return meta;
  let key = "";
  for (const raw of m[1]!.split("\n")) {
    const line = raw.trim();
    if (!line || line.startsWith("#")) continue;
    if (!/^\s/.test(raw)) {
      const kv = /^([A-Za-z_]+):\s*(.*)$/.exec(line);
      key = kv?.[1] ?? "";
      if (key === "flags" || key === "includes") {
        const flow = /^\[([^\]]*)\]/.exec(kv![2]!);
        for (const item of flow?.[1]?.split(",") ?? []) addItem(key, item);
      }
    } else if ((key === "flags" || key === "includes") && line.startsWith("- ")) {
      addItem(key, line.slice(2));
    } else if (key === "negative" && line.startsWith("phase:")) {
      meta.negativePhase = scalar(line.slice(6));
    } else if (key === "negative" && line.startsWith("type:")) {
      meta.negativeType = scalar(line.slice(5));
    }
  }

  function addItem(field: string, item: string): void {
    const value = scalar(item);
    if (!value) return;
    if (field === "flags") meta.flags.add(value);
    else meta.includes.push(value);
  }

  return meta;
}

function scalar(text: string): string {
  return text.replace(/\s+#.*$/, "").trim().replace(/^(["'])(.*)\1$/, "$2");
}
