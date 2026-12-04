// RUN: %tsllvm build %e2e/intrinsics/registry-ids.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.construct {{.*}} "Int16Array"
// CHECK: dyn.intrinsic.call 40 (
// CHECK: dyn.array.invoke {{.*}} "Array.of", 33
