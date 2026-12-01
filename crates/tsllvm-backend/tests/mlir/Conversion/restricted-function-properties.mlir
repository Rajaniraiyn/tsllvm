// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/bindings/restricted-function-properties.js -o "$tmp/restricted" && "$tmp/restricted" | FileCheck %s

// CHECK: true false false
// CHECK-NEXT: true
// CHECK-NEXT: true true 0
// CHECK-NEXT: true
// CHECK-NEXT: length,name
// CHECK-NEXT: true
// CHECK-NEXT: true
