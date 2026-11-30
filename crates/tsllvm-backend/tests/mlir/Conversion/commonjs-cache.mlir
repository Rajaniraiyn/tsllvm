// RUN: %tsllvm build %e2e/modules/modules-cjs-cache/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.open
// CHECK: dyn.closure @cjs.require, "require",
// CHECK: func.call @cjs.cache.get()
// CHECK-LABEL: func.func @mod1.load
// CHECK: %[[CACHE:[a-z]+]] = func.call @cjs.cache.get()
// CHECK: dyn.object.get %[[CACHE]], %filename
// CHECK: dyn.object.set %[[CACHE]], %filename, %module, 1
// CHECK: func.call @mod1.eval
// CHECK: dyn.object.delete %[[CACHE]], %filename, 1
// CHECK-LABEL: func.func @cjs.require
// CHECK: dyn.capture %self, 0
// CHECK: dyn.object.get %module,
// CHECK: dyn.invoke %method, %module(%specifier)
