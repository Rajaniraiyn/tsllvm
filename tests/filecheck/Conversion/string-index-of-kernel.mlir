// RUN: %tsllvm build %e2e/strings/index-of-kernel.js --emit=llvm-ir -O0 -o - | FileCheck %s
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/strings/index-of-kernel.js --pipeline='builtin.module(tsllvm-lower-to-llvm{force-intrinsic-miss=true})' -o "$tmp/search" && "$tmp/search" > "$tmp/native" && node %e2e/strings/index-of-kernel.js > "$tmp/oracle" && cmp "$tmp/oracle" "$tmp/native"

// CHECK-LABEL: define internal {{.*}} @string_search(
// CHECK: load i16
// CHECK: icmp eq i16
// CHECK: call i32 @{{bcmp|memcmp}}
