#!/usr/bin/env python3
"""Differential tests: compile each program with tsllvm and compare against Node.js.

For every tests/e2e/**/*.js file, stdout and the exit status must match
`node <file>` exactly. Stderr is not compared (uncaught error formatting
differs by design).
"""

from __future__ import annotations

import argparse
import difflib
import os
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def run(cmd: list[str], timeout: float) -> tuple[int, str, str]:
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=timeout, check=False)
    except subprocess.TimeoutExpired:
        return -1, "", f"timeout after {timeout}s"
    return p.returncode, p.stdout.decode("utf-8", "replace"), p.stderr.decode("utf-8", "replace")


def check(test: Path, args: argparse.Namespace, tmp: Path) -> tuple[str, str | None]:
    tsllvm, node, timeout = args.tsllvm, args.node, args.timeout
    rel = test.relative_to(ROOT).as_posix()
    exe = tmp / (test.stem + ".exe")
    t0 = time.monotonic()
    cmd = [tsllvm, "build", str(test), "-o", str(exe)]
    if args.target:
        cmd += ["--target", args.target]
    code, _, err = run(cmd, timeout=120)
    t_build = time.monotonic() - t0
    if code != 0:
        return rel, f"compile failed:\n{err}"
    want = run([node, str(test)], timeout)
    got = run([*args.runner.split(), str(exe)] if args.runner else [str(exe)], timeout)
    if want[:2] == got[:2]:
        return rel, None
    msg = []
    if want[0] != got[0]:
        msg.append(f"exit status: node={want[0]} tsllvm={got[0]}")
    if want[1] != got[1]:
        diff = difflib.unified_diff(
            want[1].splitlines(), got[1].splitlines(), "node", "tsllvm", lineterm=""
        )
        msg.append("\n".join(diff))
    if got[2]:
        msg.append(f"tsllvm stderr:\n{got[2][-2000:]}")
    msg.append(f"(build {t_build:.2f}s)")
    return rel, "\n".join(msg)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tsllvm", default=str(ROOT / "target/ci/tsllvm"))
    ap.add_argument("--node", default="node")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--timeout", type=float, default=30)
    ap.add_argument("--target", help="cross-compile for this Zig target triple")
    ap.add_argument("--runner", help="run executables through this command, e.g. qemu-aarch64")
    ap.add_argument("tests", nargs="*", help="files (default: tests/e2e/**/*.js)")
    args = ap.parse_args()

    tests = [Path(t).resolve() for t in args.tests] or sorted((ROOT / "tests/e2e").rglob("*.js"))
    t0 = time.monotonic()
    with (
        tempfile.TemporaryDirectory(prefix="tsllvm-difftest-") as tmp,
        ThreadPoolExecutor(args.jobs) as pool,
    ):
        results = list(pool.map(lambda t: check(t, args, Path(tmp)), tests))
    failed = [(name, msg) for name, msg in results if msg]
    for name, msg in failed:
        print(f"FAIL {name}\n{msg}\n")
    print(
        f"difftest{f' [{args.target}]' if args.target else ''}: "
        f"{len(tests) - len(failed)}/{len(tests)} passed in {time.monotonic() - t0:.1f}s"
    )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
