// RUN: %tsllvm build %e2e/ffi/memory.mjs --emit=mlir-llvm -o - | FileCheck %s
//
// The named helpers use the ordinary builtin facade, so saving an export
// as a value and calling it later uses the ordinary function ABI.
//
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK: llvm.call @tsllvm_rt_builtin_ffi
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK: llvm.call @tsllvm_rt_bigint_lit
// CHECK-LABEL: llvm.func @mod0.load
// CHECK: llvm.call @tsllvm_rt_builtin_ffi
