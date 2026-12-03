// RUN: %tsllvm build %e2e/node/fs/operations/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs_promises(
// CHECK-DAG: llvm.call @tsllvm_rt_async_park_at({{.*}}) : (!llvm.ptr, i64, i64, !llvm.ptr) -> i64
