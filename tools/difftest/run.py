#!/usr/bin/env python3
"""Differential tests: compile each program with tsllvm and compare against Node.js.

For every tests/e2e/**/*.js file:
- stdout must match `node <file>` byte for byte,
- the exit status must match,
- if Node exits with an uncaught error, tsllvm must report the same error class.
Exact stderr text (stack traces) isn't compared. A timeout on either side is a
failure.
"""

from __future__ import annotations

import argparse
import difflib
import os
import re
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ERROR_CLASS = re.compile(rb"\b([A-Z][A-Za-z]*Error)\b:")

NODE_ENV = {k: v for k, v in os.environ.items() if k not in ("NODE_OPTIONS", "FORCE_COLOR")}
NODE_ENV["NO_COLOR"] = "1"


@dataclass
class Outcome:
    code: int
    stdout: bytes
    stderr: bytes
    timed_out: bool

    def error_class(self) -> bytes | None:
        m = ERROR_CLASS.search(self.stderr)
        return m.group(1) if m else None


def run(cmd: list[str], timeout: float, env: dict[str, str] | None = None) -> Outcome:
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=timeout, check=False, env=env)
    except subprocess.TimeoutExpired as e:
        return Outcome(-1, e.stdout or b"", e.stderr or b"", True)
    return Outcome(p.returncode, p.stdout, p.stderr, False)


def show(b: bytes) -> list[str]:
    return b.decode("utf-8", "backslashreplace").splitlines()


def check(test: Path, args: argparse.Namespace, tmp: Path) -> tuple[str, str | None]:
    rel = test.relative_to(ROOT).as_posix()
    work = Path(tempfile.mkdtemp(dir=tmp))
    exe = work / "a.out"
    cmd = [args.tsllvm, "build", str(test), "-o", str(exe), f"-O{args.opt}"]
    if args.target:
        cmd += ["--target", args.target]
    t0 = time.monotonic()
    built = run(cmd, timeout=180)
    t_build = time.monotonic() - t0
    if built.code != 0 or built.timed_out:
        return rel, "compile failed:\n" + built.stderr.decode("utf-8", "replace")
    want = run([args.node, str(test)], args.timeout, NODE_ENV)
    runner = args.runner.split() if args.runner else []
    got = run([*runner, str(exe)], args.timeout)

    msg = []
    if want.timed_out or got.timed_out:
        msg.append(f"timeout: node={want.timed_out} tsllvm={got.timed_out}")
    if want.code != got.code:
        msg.append(f"exit status: node={want.code} tsllvm={got.code}")
    if want.stdout != got.stdout:
        diff = difflib.unified_diff(
            show(want.stdout), show(got.stdout), "node", "tsllvm", lineterm=""
        )
        msg.append("\n".join(diff) or "stdout differs only in bytes not shown by line diff")
    if want.code != 0 and want.error_class() != got.error_class():
        msg.append(f"error class: node={want.error_class()} tsllvm={got.error_class()}")
    if not msg:
        return rel, None
    if got.stderr:
        msg.append("tsllvm stderr:\n" + got.stderr[-2000:].decode("utf-8", "replace"))
    msg.append(f"(build {t_build:.2f}s, kept in {work})")
    return rel, "\n".join(msg)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tsllvm", default=str(ROOT / "target/ci/tsllvm"))
    ap.add_argument("--node", default="node")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--timeout", type=float, default=30)
    ap.add_argument("--opt", default="2", choices=["0", "1", "2", "3"])
    ap.add_argument("--target", help="cross-compile for this Zig target triple")
    ap.add_argument("--runner", help="run executables through this command, e.g. qemu-aarch64")
    ap.add_argument("tests", nargs="*", help="files (default: tests/e2e/**/*.js)")
    args = ap.parse_args()

    tests = [Path(t).resolve() for t in args.tests] or sorted((ROOT / "tests/e2e").rglob("*.js"))
    if not tests:
        print("difftest: no tests found", file=sys.stderr)
        return 1
    t0 = time.monotonic()
    tmp = Path(tempfile.mkdtemp(prefix="tsllvm-difftest-"))
    with ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(lambda t: check(t, args, tmp), tests))
    failed = [(name, msg) for name, msg in results if msg]
    for name, msg in failed:
        print(f"FAIL {name}\n{msg}\n")
    label = f" [{args.target or 'host'} -O{args.opt}]"
    print(
        f"difftest{label}: {len(tests) - len(failed)}/{len(tests)} passed "
        f"in {time.monotonic() - t0:.1f}s"
    )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
