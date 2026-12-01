// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/arrays/dense-builtin-writes.js -o "$tmp/fill" && "$tmp/fill" | FileCheck %s

// CHECK: 0|1.25|wide 3
// CHECK-NEXT: inherited 9
// CHECK-NEXT: 9 false 9
// CHECK-NEXT: TypeError 9|1|2
// CHECK-NEXT: 1 1
