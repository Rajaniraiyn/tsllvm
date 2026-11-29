"""Minimal parser for test262 frontmatter (the YAML block between /*--- and ---*/)."""

from __future__ import annotations

import re
from dataclasses import dataclass, field

_FRONTMATTER = re.compile(r"/\*---(.*?)---\*/", re.DOTALL)
_KEY = re.compile(r"^([A-Za-z_]+):\s*(.*)$")


@dataclass
class Metadata:
    flags: set[str] = field(default_factory=set)
    features: set[str] = field(default_factory=set)
    includes: list[str] = field(default_factory=list)
    negative_phase: str | None = None
    negative_type: str | None = None


def _inline_list(value: str) -> list[str] | None:
    value = value.strip()
    if value.startswith("[") and value.endswith("]"):
        return [v.strip().strip("'\"") for v in value[1:-1].split(",") if v.strip()]
    return None


def parse(source: str) -> Metadata:
    meta = Metadata()
    m = _FRONTMATTER.search(source)
    if not m:
        return meta
    key: str | None = None
    lists: dict[str, list[str]] = {"flags": [], "features": [], "includes": []}
    for raw in m.group(1).splitlines():
        if not raw.strip() or raw.lstrip().startswith("#"):
            continue
        indented = raw[0] in " \t"
        line = raw.strip()
        if not indented:
            km = _KEY.match(line)
            if not km:
                key = None
                continue
            key, value = km.group(1), km.group(2)
            if key in lists:
                items = _inline_list(value)
                if items is not None:
                    lists[key].extend(items)
            continue
        if key in lists and line.startswith("- "):
            lists[key].append(line[2:].strip().strip("'\""))
        elif key == "negative":
            km = _KEY.match(line)
            if km and km.group(1) == "phase":
                meta.negative_phase = km.group(2).strip()
            elif km and km.group(1) == "type":
                meta.negative_type = km.group(2).strip()
    meta.flags = set(lists["flags"])
    meta.features = set(lists["features"])
    meta.includes = lists["includes"]
    return meta
