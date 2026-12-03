// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/heap/layout-edges.js -o "$tmp/layouts" && TSLLVM_GC_STRESS=1 "$tmp/layouts" | FileCheck %s

// CHECK: true false true
// CHECK-NEXT: 1.25 3 23
// CHECK-NEXT: 19901 2
// CHECK-NEXT: true 1.5
