// RUN: %tsllvm build %e2e/modules/modules-cjs-errors/main.cjs --emit=dyn -o - | FileCheck %s
// RUN: %tsllvm build %e2e/modules/modules-cjs-errors/main.cjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// CHECK-LABEL: func.func @mod1.require
// CHECK: dyn.string "./absent.cjs"
// CHECK: dyn.cjs.missing %parent, %specifier
// CHECK-LABEL: func.func @cjs.module.require
// CHECK: dyn.cjs.validate %argument
// CHECK-NEXT: dyn.is_exception %specifier

// NATIVE-LABEL: llvm.func @mod1.require
// NATIVE: llvm.call @tsllvm_rt_cjs_missing
// NATIVE-LABEL: llvm.func @cjs.module.require
// NATIVE: llvm.call @tsllvm_rt_cjs_validate
