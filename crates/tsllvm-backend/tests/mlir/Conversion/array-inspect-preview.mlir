// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/arrays/array-inspect-preview.js -o "$tmp/preview" && "$tmp/preview" | FileCheck %s

// CHECK: ... 30 more items
// CHECK: <1 empty item>,
// CHECK-NEXT: ... 30 more items,
// CHECK-NEXT: [length]: 130,
// CHECK-NEXT: extra: true,
// CHECK-NEXT: Symbol(extra): 42
// CHECK-NEXT: ]
// CHECK-NEXT: 130 98 100 129 extra
