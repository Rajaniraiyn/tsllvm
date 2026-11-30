// RUN: %tsllvm build %e2e/ffi/errors.mjs --emit=mlir-llvm -o - | FileCheck %s

// CHECK: llvm.call @tsllvm_rt_ffi_open_begin
// CHECK: llvm.call @tsllvm_rt_ffi_open_error
// CHECK: llvm.call @tsllvm_rt_ffi_open_finish
