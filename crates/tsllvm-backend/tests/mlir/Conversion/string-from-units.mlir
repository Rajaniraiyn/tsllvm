// RUN: %tsllvm build %e2e/strings/from-units.js --emit=mlir-llvm -o - | FileCheck %s
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/strings/from-units.js --pipeline='builtin.module(tsllvm-lower-to-llvm{force-intrinsic-miss=true})' -o "$tmp/units" && "$tmp/units" > "$tmp/native" && node %e2e/strings/from-units.js > "$tmp/oracle" && cmp "$tmp/oracle" "$tmp/native"

// CHECK-DAG: llvm.call @tsllvm_rt_builtin_String_fromCharCode
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_String_fromCodePoint
// CHECK-DAG: llvm.call @tsllvm_rt_instanceof
// CHECK-DAG: llvm.mlir.global private constant {{.*}}("mixed.toWellFormed\00")
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_Symbol
