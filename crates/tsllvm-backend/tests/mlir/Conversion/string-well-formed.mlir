// RUN: %tsllvm build %e2e/strings/well-formed.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.invoke {{.*}} "value.isWellFormed"
// CHECK: dyn.invoke {{.*}} "value.toWellFormed"
