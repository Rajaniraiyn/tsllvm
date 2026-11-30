// RUN: %tsllvm build %e2e/async/promise-try.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "Promise", 0
// CHECK: dyn.string "try"
// CHECK: dyn.object.get
// CHECK: dyn.invoke {{.*}} "Promise.try"
