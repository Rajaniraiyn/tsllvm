// RUN: %tsllvm build %e2e/node-argument-validation/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK: llvm.call @tsllvm_rt_builtin_buffer(
// CHECK: llvm.call @tsllvm_rt_builtin_fs(
// CHECK: llvm.call @tsllvm_rt_builtin_os(
// CHECK: llvm.call @tsllvm_rt_builtin_path(
