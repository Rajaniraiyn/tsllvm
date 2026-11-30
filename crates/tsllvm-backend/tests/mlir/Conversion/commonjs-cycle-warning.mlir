// RUN: %tsllvm build %e2e/modules/modules-cjs-cycle-warning/main.cjs --emit=dyn -o - | FileCheck %s
// RUN: %tsllvm build %e2e/modules/modules-cjs-cycle-warning/main.cjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// CHECK-LABEL: func.func @mod1.activate
// CHECK: dyn.cjs.partial_exports %current
// CHECK: func.call @mod1.eval
// CHECK: dyn.cjs.restore_exports %module
// CHECK-LABEL: func.func @tsjs_main
// CHECK: dyn.async.install
// CHECK: dyn.async.drain false

// NATIVE-LABEL: llvm.func @mod1.activate
// NATIVE: llvm.call @tsllvm_rt_cjs_partial_exports
// NATIVE: llvm.call @tsllvm_rt_cjs_restore_exports
