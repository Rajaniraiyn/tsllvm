// RUN: %tsllvm build %e2e/node-encoded-bytes/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_buffer(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs_promises(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_process(
