// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/binary/typed-index-lookup.js -o "$tmp/lookup" && "$tmp/lookup" | FileCheck %s

// CHECK: 0 7 true true
// CHECK-NEXT: 2 undefined false false
// CHECK-NEXT: -0 undefined false false
// CHECK-NEXT: 1.25 undefined false false
// CHECK-NEXT: NaN undefined false false
// CHECK-NEXT: 01 named true false
