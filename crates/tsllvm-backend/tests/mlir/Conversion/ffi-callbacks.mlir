// RUN: %tsllvm build %e2e/ffi/callbacks.mjs --target=x86_64-unknown-linux-gnu --emit=mlir-llvm -o - | FileCheck %s

// CHECK-LABEL: llvm.func internal @tsjs.ffi.bpbILf
// CHECK: llvm.call %{{[^ (]+}}({{.*}}) : !llvm.ptr, (!llvm.ptr, i8 {llvm.signext}, i32, i64, f32) -> (i8 {llvm.signext})
// CHECK-LABEL: llvm.func internal @tsjs.ffi.dppid
// CHECK: llvm.call %{{[^ (]+}}({{.*}}) : !llvm.ptr, (!llvm.ptr, !llvm.ptr, i32, f64) -> f64
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK: llvm.call @tsllvm_rt_ffi_open_bind
// CHECK: llvm.call @tsllvm_rt_invoke
