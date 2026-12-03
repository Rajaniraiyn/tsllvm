// RUN: %tsllvm build %e2e/node/platform/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_os
