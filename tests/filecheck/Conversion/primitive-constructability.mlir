// RUN: %tsllvm build %e2e/bigint/primitive-constructability.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "Symbol", 0
// CHECK: dyn.realm.get "BigInt", 0
// CHECK: dyn.intrinsic.pristine
// CHECK: dyn.string "construct"
// CHECK: dyn.class
// CHECK: dyn.construct
