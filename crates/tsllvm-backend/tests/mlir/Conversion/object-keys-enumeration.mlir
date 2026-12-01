// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/objects/object-keys-enumeration.js -o "$tmp/keys" && "$tmp/keys" | FileCheck %s

// CHECK: first|second
// CHECK-NEXT: value first
// CHECK-NEXT: 0|1
// CHECK-NEXT: b keys|b|a
