// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/functions/native-function-source.js -o "$tmp/source" && "$tmp/source" | FileCheck %s

// CHECK: bound add 11
// CHECK-NEXT: function () { [native code] }
// CHECK-NEXT: function () { [native code] }
// CHECK-NEXT: function () { [native code] }
// CHECK-NEXT: function () { [native code] }
