#!/usr/bin/env python3
"""test262 conformance runner for tsllvm.

Modes:
  parse  Check Script/Module parsing and early errors with `tsllvm parse --batch`.
         A test passes iff it fails to parse exactly when `negative.phase` is `parse`.

A baseline of expected failures acts as a ratchet. The run fails on any new failure
and on any test that now passes but is still listed in the baseline
(pass --update-baseline to rewrite it).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import metadata

ROOT = Path(__file__).resolve().parents[2]


def discover(test262: Path, prefixes: list[str]) -> list[Path]:
    tests = sorted((test262 / "test").rglob("*.js"))
    tests = [t for t in tests if "_FIXTURE" not in t.name]
    if prefixes:
        rel = lambda t: t.relative_to(test262 / "test").as_posix()
        tests = [t for t in tests if any(rel(t).startswith(p) for p in prefixes)]
    return tests


def variants(meta: metadata.Metadata) -> list[tuple[str, bool, bool]]:
    """(suffix, module, strict) per test262 INTERPRETING.md."""
    if "module" in meta.flags:
        return [("module", True, False)]
    if "raw" in meta.flags or "noStrict" in meta.flags:
        return [("sloppy", False, False)]
    if "onlyStrict" in meta.flags:
        return [("strict", False, True)]
    return [("sloppy", False, False), ("strict", False, True)]


def in_shard(test_id: str, index: int, count: int) -> bool:
    if count == 1:
        return True
    h = int.from_bytes(hashlib.blake2b(test_id.encode(), digest_size=8).digest(), "big")
    return h % count == index


def run_batch(binary: str, items: list[dict]) -> list[dict]:
    """Run items through one batch process, resuming after any input that crashes it."""
    results: list[dict] = []
    while len(results) < len(items):
        rest = items[len(results) :]
        payload = "".join(json.dumps(i) + "\n" for i in rest)
        proc = subprocess.run(
            [binary, "parse", "--batch"], input=payload, capture_output=True, text=True, check=False
        )
        # Split on \n only: str.splitlines() also splits on U+2028, U+0085, etc.,
        # which serde_json leaves unescaped inside error messages.
        for line in proc.stdout.split("\n"):
            if not line:
                continue
            try:
                results.append(json.loads(line))
            except json.JSONDecodeError:
                break  # truncated final line from a crash
            if len(results) == len(items):
                break
        if len(results) < len(items) and proc.returncode != 0:
            # Results are in input order, so the next item is the one that crashed.
            crashed = items[len(results)]
            results.append({"path": crashed["path"], "ok": False, "crash": proc.stderr[-2000:]})
        elif len(results) < len(items):
            raise RuntimeError(f"engine exited 0 after {len(results)}/{len(items)} results")
    return results


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--mode", default="parse", choices=["parse"])
    ap.add_argument("--tsllvm", default=str(ROOT / "target/ci/tsllvm"))
    ap.add_argument("--test262", default=str(ROOT / "third_party/test262"))
    ap.add_argument("--baseline", default=None)
    ap.add_argument("--shard", default="1/1", help="i/n, 1-based")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--update-baseline", action="store_true")
    ap.add_argument("--out", default=str(ROOT / "out"))
    ap.add_argument(
        "prefix",
        nargs="*",
        help="only run tests under these paths, e.g. language/expressions",
    )
    args = ap.parse_args()

    shard_i, shard_n = (int(x) for x in args.shard.split("/"))
    test262 = Path(args.test262)
    baseline_path = Path(args.baseline or ROOT / f"conformance/test262-{args.mode}.txt")
    t0 = time.monotonic()

    items, expected_fail = [], {}
    for path in discover(test262, args.prefix):
        rel = path.relative_to(test262 / "test").as_posix()
        meta = metadata.parse(path.read_text(encoding="utf-8", errors="replace"))
        for suffix, module, strict in variants(meta):
            test_id = f"{rel}:{suffix}"
            if not in_shard(test_id, shard_i - 1, shard_n):
                continue
            items.append({"id": test_id, "path": str(path), "module": module, "strict": strict})
            expected_fail[test_id] = meta.negative_phase == "parse"

    chunks = [items[i :: args.jobs] for i in range(args.jobs)]
    with ThreadPoolExecutor(args.jobs) as pool:
        outputs = list(pool.map(lambda c: run_batch(args.tsllvm, c) if c else [], chunks))

    failures: dict[str, str] = {}
    for chunk, results in zip(chunks, outputs):
        for item, res in zip(chunk, results):
            parsed_ok = res.get("ok", False) and "crash" not in res
            if parsed_ok == expected_fail[item["id"]] or "crash" in res:
                why = (
                    "crash"
                    if "crash" in res
                    else ("accepted invalid" if parsed_ok else "rejected valid")
                )
                failures[item["id"]] = why

    total = len(items)
    passed = total - len(failures)
    print(
        f"test262 {args.mode} shard {args.shard}: {passed}/{total} passed "
        f"({100 * passed / max(total, 1):.2f}%) in {time.monotonic() - t0:.1f}s"
    )

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    (out / f"test262-{args.mode}-{shard_i}of{shard_n}.failures.txt").write_text(
        "".join(f"{k}\n" for k in sorted(failures))
    )
    (out / f"test262-{args.mode}-{shard_i}of{shard_n}.json").write_text(
        json.dumps(
            {"total": total, "passed": passed, "failures": failures},
            indent=1,
            sort_keys=True,
        )
    )

    if args.prefix and args.update_baseline:
        print("refusing to update the baseline from a filtered run", file=sys.stderr)
        return 2
    if args.update_baseline:
        if shard_n != 1:
            print("--update-baseline requires --shard 1/1", file=sys.stderr)
            return 2
        baseline_path.write_text("".join(f"{k}\n" for k in sorted(failures)))
        print(f"wrote {len(failures)} expected failures to {baseline_path}")
        return 0

    known = set()
    if baseline_path.exists():
        known = {ln.strip() for ln in baseline_path.read_text().splitlines() if ln.strip()}
    in_scope = set(expected_fail)
    known &= in_scope
    regressions = sorted(set(failures) - known)
    fixed = sorted(known - set(failures))
    for t in regressions[:200]:
        print(f"NEW FAILURE ({failures[t]}): {t}")
    for t in fixed[:200]:
        print(f"NOW PASSING (remove from baseline): {t}")
    if regressions or fixed:
        print(
            f"{len(regressions)} new failures, {len(fixed)} newly passing. "
            f"If intended, rerun with --update-baseline.",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
