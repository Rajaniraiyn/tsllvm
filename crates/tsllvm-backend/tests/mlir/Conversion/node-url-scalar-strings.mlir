// RUN: %tsllvm build %e2e/node/url/scalar-strings/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_url(
// CHECK-DAG: llvm.call @tsllvm_rt_object_get_literal(
