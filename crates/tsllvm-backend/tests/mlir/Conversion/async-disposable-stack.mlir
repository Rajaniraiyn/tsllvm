// RUN: %tsllvm build %e2e/async/async-disposable-stack.js --emit=dyn -o - | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/heap/async-disposable-resource-roots.js -o "$temp/program" && TSLLVM_GC_STRESS=1 TSLLVM_GC_STATS=1 "$temp/program" 2>&1 | FileCheck %s --check-prefix=ROOTS

// CHECK: dyn.async.install
// CHECK: dyn.realm.get "AsyncDisposableStack", 0
// CHECK: dyn.class.create
// CHECK: dyn.invoke {{.*}} "stack.disposeAsync"
// CHECK: dyn.await

// ROOTS: lexical resource
// ROOTS-NEXT: pending resource
// ROOTS-NEXT: settled
// ROOTS-NEXT: tsllvm gc collections={{[1-9][0-9]*}}
