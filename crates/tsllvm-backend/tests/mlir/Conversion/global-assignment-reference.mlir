// RUN: %tsllvm build %e2e/bindings/global-assignment-reference.cjs --script --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @tsjs_assignMissing_
// CHECK: %[[NAME:[a-z0-9]+]] = dyn.string "missingBeforeRhs"
// CHECK: %[[REF:[a-z0-9]+]] = dyn.intrinsic.call {{[0-9]+}} (%[[NAME]])
// CHECK: dyn.object.set
// CHECK: %[[STORE:[a-z0-9]+]] = dyn.string "missingBeforeRhs"
// CHECK: %[[STRICT:[a-z0-9]+]] = dyn.bool true
// CHECK: dyn.intrinsic.call {{[0-9]+}} (%[[STORE]], {{[^,]+}}, %[[STRICT]], %[[REF]])
