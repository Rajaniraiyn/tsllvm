// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/arrays/join-native-strings.js -o "$tmp/join" && "$tmp/join" | FileCheck %s

// CHECK: a,,b 1,2
// CHECK-NEXT: a|b
// CHECK-NEXT: custom
