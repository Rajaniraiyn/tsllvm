// RUN: %tsllvm build %e2e/modules/modules-cjs-edges/main.cjs --emit=dyn -o - | FileCheck %s
// RUN: %tsllvm build %e2e/modules/modules-cjs-edges/main.cjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// CHECK-LABEL: func.func @mod1.open
// CHECK: dyn.cjs.child %parent, {{.*}}, 0
// CHECK-LABEL: func.func @mod1.load_from
// CHECK: dyn.cjs.child %parent, %current, 1
// CHECK: dyn.cjs.child %parent, %module, 2
// CHECK-LABEL: func.func @cjs.prototype.get
// CHECK: dyn.cjs.install_parent %prototype

// NATIVE-LABEL: llvm.func @mod1.open
// NATIVE: llvm.call @tsllvm_rt_cjs_child({{.*}}) : (i64, i64, i64) -> i64
// NATIVE-LABEL: llvm.func @cjs.prototype.get
// NATIVE: llvm.call @tsllvm_rt_cjs_install_parent
