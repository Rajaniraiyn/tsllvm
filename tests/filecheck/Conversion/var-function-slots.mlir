// RUN: %tsllvm build %e2e/bindings/var-function-slots.js --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @tsjs_sloppy_
// CHECK: %[[SLOT:v[0-9]+]] = dyn.local
// CHECK: %[[CLOSURE:v[0-9]+]] = dyn.closure
// CHECK: dyn.store %[[CLOSURE]], %[[SLOT]]
// CHECK: dyn.print
// CHECK: dyn.store {{.*}}, %[[SLOT]]

// CHECK-LABEL: func.func @tsjs_strict_
// CHECK: %[[STRICT_SLOT:v[0-9]+]] = dyn.local
// CHECK: dyn.store {{.*}}, %[[STRICT_SLOT]]
// CHECK: %[[VALUE:v[0-9]+]] = dyn.object.get
// CHECK: dyn.store %[[VALUE]], %[[STRICT_SLOT]]
