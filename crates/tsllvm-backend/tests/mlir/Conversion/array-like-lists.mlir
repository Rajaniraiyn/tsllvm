// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/functions/array-like-lists.js -o "$tmp/lists" && "$tmp/lists" | FileCheck %s

// CHECK: 4|5|8
// CHECK-NEXT: 1|2|undefined
// CHECK-NEXT: ab
// CHECK-NEXT: first key
// CHECK-NEXT: TypeError
// CHECK-NOT: late key
