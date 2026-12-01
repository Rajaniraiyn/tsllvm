// RUN: %tsllvm build %e2e/ffi/linked.mjs --emit=mlir-llvm --ffi-link ./libinterop.so -o - | FileCheck %s --implicit-check-not=@ffi_after_invalid_signature
// RUN: %tsllvm build %e2e/ffi/linked.mjs --emit=mlir-llvm --ffi-link ./other.so -o - | FileCheck %s --check-prefix=OTHER

// CHECK-LABEL: llvm.func internal @tsjs.ffi.linked.point_translate.ipii
// CHECK: llvm.call @tsllvm_rt_ffi_prepare
// CHECK: llvm.call @point_translate({{.*}}) : (!llvm.ptr, i32, i32) -> i32
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK: llvm.mlir.addressof @point_translate
// CHECK: llvm.call @tsllvm_rt_ffi_open_bind
// CHECK: llvm.call @tsllvm_rt_ffi_open_error

// OTHER-LABEL: llvm.func internal @tsjs.ffi.ipii
// OTHER: llvm.call %{{[^ (]+}}({{.*}}) : !llvm.ptr, (!llvm.ptr, i32, i32) -> i32
