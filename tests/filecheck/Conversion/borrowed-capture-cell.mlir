// RUN: %tsllvm build %e2e/bindings/borrowed-capture-cell.js --emit=mlir-llvm -o - | FileCheck %s

// CHECK: "tsllvm private binding"
// CHECK-LABEL: llvm.func @tsjs_update_{{[0-9]+}}(
// CHECK-NOT: llvm.call @tsllvm_rt_cell
// A heap safepoint's root array can be the first alloca, so find the
// binding's stack slot through its initializing store.
// CHECK: llvm.store %arg0, %[[SUM:[0-9]+]] {{.*}}tbaa
// CHECK: llvm.call @tsjs_closure.2(%[[SUM]],
// CHECK-NOT: llvm.call @tsllvm_rt_cell
// CHECK-LABEL: llvm.func @tsjs_closure.2(
// CHECK-SAME: !llvm.ptr {llvm.nocapture}
// CHECK-LABEL: llvm.func @tsjs_escapes_{{[0-9]+}}(
// CHECK: llvm.call @tsllvm_rt_cell(
// CHECK-LABEL: llvm.func @tsjs_closure.5(
// CHECK-NOT: llvm.nocapture
// CHECK: llvm.call @tsllvm_rt_closure
// CHECK-LABEL: llvm.func @tsjs_readDuringWrite_{{[0-9]+}}(
// CHECK: llvm.alloca
// CHECK: !llvm.ptr {llvm.nocapture, llvm.readonly}
