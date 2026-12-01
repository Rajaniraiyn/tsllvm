// RUN: %tsllvm build %e2e/heap/cold-path-weights.js --emit=llvm-ir -o - --print=passes -O2 -C hot-cold-splitting=on 2>&1 >/dev/null | FileCheck %s --check-prefixes=PIPELINE,ON
// RUN: %tsllvm build %e2e/heap/cold-path-weights.js --emit=llvm-ir -o - --print=passes -O2 -C hot-cold-splitting=off 2>&1 >/dev/null | FileCheck %s --check-prefix=PIPELINE --implicit-check-not=hotcoldsplit
// RUN: %tsllvm build %e2e/heap/cold-path-weights.js --emit=llvm-ir -o - --print=passes -O0 -C hot-cold-splitting=on 2>&1 >/dev/null | FileCheck %s --check-prefix=PIPELINE --implicit-check-not=hotcoldsplit
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/heap/cold-path-weights.js -O2 -C hot-cold-splitting=on -o "$temp/program" && node %e2e/heap/cold-path-weights.js >"$temp/node" && TSLLVM_GC_STRESS=1 "$temp/program" >"$temp/native" && diff "$temp/node" "$temp/native"

// PIPELINE: LLVM pipeline:
// ON-SAME: hotcoldsplit
