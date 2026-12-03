// RUN: %tsllvm build %e2e/console/shared-format.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_console
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_util
// CHECK-DAG: llvm.call @tsllvm_rt_invoke_inline
