// RUN: %tsllvm build %e2e/async/async-disposable-stack.js --emit=dyn -o - | FileCheck %s
// RUN: %tsllvm build %e2e/test262-host/disposable-resource-roots.js --test262-host --emit=dyn -o - | FileCheck %s --check-prefix=ROOTS

// CHECK: dyn.async.install
// CHECK: dyn.realm.get "AsyncDisposableStack", 0
// CHECK: dyn.class.create
// CHECK: dyn.invoke {{.*}} "stack.disposeAsync"
// CHECK: dyn.await

// ROOTS-DAG: dyn.disposal.add
// ROOTS-DAG: dyn.invoke {{.*}} "$262.gc"
// ROOTS-DAG: dyn.invoke {{.*}} "stack.disposeAsync"
