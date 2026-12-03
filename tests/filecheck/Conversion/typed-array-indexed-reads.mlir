// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/binary/typed-array-indexed-reads.js -o "$tmp/indexed" && "$tmp/indexed" | FileCheck %s

// CHECK: 4|5||
// CHECK-NEXT: -1 true
// CHECK-NEXT: 4 0 8
