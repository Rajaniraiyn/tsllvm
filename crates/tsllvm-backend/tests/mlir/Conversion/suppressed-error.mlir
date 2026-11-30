// RUN: %tsllvm build %e2e/objects/suppressed-error.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "SuppressedError", 0
// CHECK: dyn.invoke {{.*}} "SuppressedError"
// CHECK: dyn.realm.get "SuppressedError", 0
// CHECK: dyn.construct {{.*}} "SuppressedError"
