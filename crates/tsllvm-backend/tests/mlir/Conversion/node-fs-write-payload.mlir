// RUN: %tsllvm build %e2e/node-fs-write-payload/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs_promises(
// CHECK-DAG: llvm.call @tsllvm_rt_async_park(
