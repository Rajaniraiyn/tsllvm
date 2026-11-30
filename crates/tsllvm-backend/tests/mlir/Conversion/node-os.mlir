// RUN: %tsllvm build %e2e/node-os/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_os
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_module
