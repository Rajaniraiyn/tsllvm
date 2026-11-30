// RUN: %tsllvm build %e2e/bigint/property-keys.js --emit=dyn -o - | FileCheck %s

// CHECK-NOT: dyn.bigint
// CHECK: dyn.string "255"
// CHECK: dyn.string "9007199254740993"
// CHECK: dyn.string "8"
// CHECK-NOT: dyn.bigint
// CHECK: dyn.class.
// CHECK: dyn.string "255"
// CHECK: dyn.string "8"
// CHECK: dyn.string "9007199254740993"
// CHECK-NOT: dyn.bigint
