// RUN: %tsllvm build %e2e/node-path/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_path(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_path_win32(
