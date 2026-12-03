// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/arrays/sparse-growth.js -o "$tmp/sparse" && "$tmp/sparse" | FileCheck %s

// CHECK: 609950 24 609949
// CHECK-NEXT: 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24
// CHECK-NEXT: false false true
// CHECK-NEXT: 1325 12 false
