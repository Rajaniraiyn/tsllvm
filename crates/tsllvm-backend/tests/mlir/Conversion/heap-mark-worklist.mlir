// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/heap/mark-worklist.js -o "$temp/program" && TSLLVM_GC_STATS=1 "$temp/program" 2>&1 | FileCheck %s

// CHECK: live 0 live 256 25666847
// CHECK-NEXT: tsllvm gc collections={{[1-9][0-9]*}}
