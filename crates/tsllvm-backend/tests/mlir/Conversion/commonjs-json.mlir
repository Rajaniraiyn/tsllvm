// RUN: %tsllvm build %e2e/modules/modules-cjs-json/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod1.eval
// CHECK: %[[TEXT:[a-z0-9]+]] = dyn.string "{{.*}}require condition
// CHECK-NEXT: %[[PARSED:[a-z0-9]+]] = dyn.intrinsic.call {{[0-9]+}} (%[[TEXT]])
// CHECK-NEXT: dyn.is_exception %[[PARSED]]
// CHECK: dyn.take_exception
// CHECK: dyn.raise
// CHECK: dyn.object.define {{.*}}, %[[PARSED]], 0
// CHECK-LABEL: func.func @mod1.load
// CHECK: func.call @cjs.cache.get()
