// RUN: %tsllvm build %e2e/modules/modules-cjs-record/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.eval
// CHECK: dyn.string "module"
// CHECK: dyn.object.get %wrapper,
// CHECK: dyn.invoke
// CHECK-LABEL: func.func @mod0.open
// CHECK: func.call @cjs.prototype.get()
// CHECK: dyn.object.define {{.*}}, 1
// CHECK-LABEL: func.func @mod0.load
// CHECK: dyn.object.set {{.*}}, 1
// CHECK-LABEL: func.func @mod0.require
// CHECK: func.call @mod1.load
// CHECK-LABEL: func.func @cjs.prototype.get
// CHECK: dyn.closure @cjs.module.require
// CHECK-LABEL: func.func @cjs.module.require
// CHECK: func.call @mod0.require
