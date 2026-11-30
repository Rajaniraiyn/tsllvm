// RUN: %tsllvm build %e2e/objects/disposable-stack.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "DisposableStack", 0
// CHECK: dyn.class.create
// CHECK: dyn.construct
// CHECK: dyn.string "use"
// CHECK: dyn.invoke {{.*}} "stack.use"
// CHECK: dyn.string "move"
// CHECK: dyn.invoke {{.*}} "stack.move"
