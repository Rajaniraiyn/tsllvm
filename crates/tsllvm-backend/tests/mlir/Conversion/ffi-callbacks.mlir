// RUN: %tsllvm build %e2e/ffi/callbacks.mjs --emit=mlir-llvm -o - | FileCheck %s

// CHECK-LABEL: llvm.func internal @tsjs.ffi.dppid
// CHECK: llvm.call %{{[^ (]+}}({{.*}}) : !llvm.ptr, (!llvm.ptr, !llvm.ptr, i32, f64) -> f64
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK: llvm.call @tsllvm_rt_ffi_open_bind
// CHECK: llvm.call @tsllvm_rt_invoke
