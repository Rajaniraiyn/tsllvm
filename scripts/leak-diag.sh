#!/usr/bin/env bash
# Temporary: RSS growth diagnostics for long-running workloads (#716).
set -uo pipefail
ulimit -c 0
test -x /usr/bin/time || sudo apt-get install -y --no-install-recommends time >/dev/null
root=$PWD
tsllvm=$root/target/ci/tsllvm
stage=$RUNNER_TEMP/stage
user=$(id -un)

capped() { # capped <memory> <seconds> cmd...
  local mem=$1 secs=$2; shift 2
  sudo -n systemd-run --scope --quiet --collect -p MemoryMax="$mem" -p MemorySwapMax=0 -- \
    sudo -n -u "$user" env -i PATH="$PATH" HOME="$HOME" TSLLVM_GC_STATS=1 \
    /usr/bin/time -f "time: maxrss_kib=%M wall_s=%e" timeout "$secs" "$@"
}

polls() { # count poll sites per function in lowered MLIR
  awk '/llvm.func /{match($0,/@[^(]+/); fn=substr($0,RSTART,RLENGTH)}
       /tsllvm_rt_heap_poll_due|tsllvm_rt_heap_resume_poll_due/{n[fn]++; total++}
       /tsllvm_rt_heap_push_frame/{p++}
       END{c=0; for (f in n) c++; print "poll sites:", total+0, "root pushes:", p+0, "functions with polls:", c;
           for (f in n) print "  ", f, n[f]}' "$1" | head -40
}

probe() { # probe <dir> <source> <arg-1x> <arg-10x>
  local dir=$1 src=$2 one=$3 ten=$4
  echo "::group::$src"
  (cd "$dir" && /usr/bin/time -f "compile: maxrss_kib=%M wall_s=%e" "$tsllvm" build "$src" -o probe.exe) || { echo "::endgroup::"; return; }
  (cd "$dir" && "$tsllvm" build "$src" --emit=mlir-llvm -o probe.llvm.mlir) && polls "$dir/probe.llvm.mlir"
  rm -f "$dir/probe.llvm.mlir"
  for arg in "$one" "$ten"; do
    echo "--- node $arg"; (cd "$dir" && capped 3G 120 node "$src" "$arg" 2>&1 | tail -3)
    echo "--- native $arg"; (cd "$dir" && capped 3G 120 ./probe.exe "$arg" 2>&1 | tail -8)
  done
  echo "::endgroup::"
}

for f in required-library-ceiling/main.cjs string-call-ceiling.js string-call-ceiling.mjs callback-call-ceiling.js callback-call-ceiling.cjs synchronous-memory-ceiling.js; do
  probe "$root/tests/e2e/heap" "$f" 1x 10x
done

node scripts/project-survey.ts --stage "$stage" --project long-marked --project long-lodash --project long-async >/dev/null
probe "$stage/long-marked" long-marked.mjs 1 10
probe "$stage/long-lodash" long-lodash.cjs 1 3
probe "$stage/long-async" long-async.mjs 1 10
