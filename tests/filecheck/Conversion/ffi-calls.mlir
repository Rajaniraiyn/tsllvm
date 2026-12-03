// RUN: %tsllvm build %e2e/ffi/libc.mjs --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/ffi/libc.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LLVM

// DYN: dyn.ffi.open {{.*}} ["abs:ii", "labs:ll", "strlen:Lp", "strtof:fpp", "strtod:dpp", "memset:ppiL"]

// LLVM-LABEL: llvm.func internal @tsjs.ffi.ii
// LLVM: llvm.call @tsllvm_rt_ffi_prepare
// LLVM: llvm.call @tsllvm_rt_ffi_convert
// LLVM: llvm.call %{{[^ (]+}}(%{{[^ )]+}}) : !llvm.ptr, (i32) -> i32
// LLVM: llvm.call @tsllvm_rt_ffi_box
// LLVM-LABEL: llvm.func @mod0.eval
// LLVM: llvm.call @tsllvm_rt_ffi_open_begin
// LLVM: llvm.mlir.addressof @tsjs.ffi.ii
// LLVM: llvm.call @tsllvm_rt_ffi_open_bind
// LLVM: llvm.call @tsllvm_rt_ffi_open_finish
