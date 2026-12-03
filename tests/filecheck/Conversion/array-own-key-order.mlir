// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/arrays/array-own-key-order.js -o "$tmp/keys" && "$tmp/keys" | FileCheck %s

// CHECK: packed 0|1|2|length|z|4294967295|a|Symbol(first)|Symbol(second)
// CHECK-NEXT: sparse 3|100000|length|z|Symbol(third)
// CHECK-NEXT: typed 0|1|01|a|Symbol(fourth)
// CHECK-NEXT: packed symbols Symbol(first)|Symbol(second)
// CHECK-NEXT: sparse symbols Symbol(third)
// CHECK-NEXT: typed symbols Symbol(fourth)
// CHECK-NEXT: proxy symbols Symbol(second)|Symbol(first)
