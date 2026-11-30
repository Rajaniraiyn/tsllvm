// RUN: %tsllvm build %e2e/ffi/views.mjs --emit=mlir-llvm -o - | FileCheck %s

// CHECK-LABEL: llvm.func @mod0.eval
// CHECK: llvm.call @tsllvm_rt_builtin_ffi
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK: llvm.call @tsllvm_rt_builtin_ffi
// CHECK: llvm.call @tsllvm_rt_invoke
