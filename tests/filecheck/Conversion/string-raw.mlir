// RUN: %tsllvm build %e2e/strings/string-raw.js --emit=mlir-llvm -o - | FileCheck %s
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/strings/string-raw.js --pipeline='builtin.module(tsllvm-lower-to-llvm{force-intrinsic-miss=true})' -o "$tmp/raw" && "$tmp/raw" > "$tmp/native" && node %e2e/strings/string-raw.js > "$tmp/oracle" && cmp "$tmp/oracle" "$tmp/native"

// CHECK: llvm.call @tsllvm_rt_builtin_String_raw
