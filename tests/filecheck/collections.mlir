// RUN: %tsllvm emit-mlir %e2e/collections/keyed-collections.js | FileCheck %s --check-prefix=STRONG
// RUN: %tsllvm emit-mlir %e2e/collections/weak-collections.js | FileCheck %s --check-prefix=WEAK
// RUN: %tsllvm emit-mlir %e2e/collections/collection-group-by.js | FileCheck %s --check-prefix=GROUP
// RUN: %tsllvm emit-mlir %e2e/collections/set-methods.js | FileCheck %s --check-prefix=SET
// RUN: %tsllvm build %e2e/collections/keyed-collections.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// STRONG-DAG: dyn.realm.get "Map", 0
// STRONG-DAG: dyn.realm.get "Set", 0
// STRONG-DAG: dyn.construct {{.*}} "Map"
// STRONG-DAG: dyn.array.invoke {{.*}} "map.entries",
// STRONG-DAG: dyn.iterator.open
// STRONG-DAG: dyn.iterator.step
// WEAK-DAG: dyn.realm.get "WeakMap", 0
// WEAK-DAG: dyn.realm.get "WeakSet", 0
// WEAK-DAG: dyn.realm.get "WeakRef", 0
// WEAK-DAG: dyn.realm.get "FinalizationRegistry", 0
// WEAK-DAG: dyn.invoke {{.*}} "registry.register"
// GROUP-DAG: dyn.invoke {{.*}} "Object.groupBy"
// GROUP-DAG: dyn.invoke {{.*}} "Map.groupBy"
// SET-DAG: dyn.invoke {{.*}} "a.intersection"
// SET-DAG: dyn.invoke {{.*}} "a.symmetricDifference"
// SET-DAG: dyn.invoke {{.*}} "receiver.isSupersetOf"
// ABI-DAG: llvm.call @tsllvm_rt_realm_get
// ABI-DAG: llvm.call @tsllvm_rt_construct
// ABI-DAG: llvm.call @tsllvm_rt_invoke
// ABI-DAG: llvm.call @tsllvm_rt_iterator_open
// ABI-DAG: llvm.call @tsllvm_rt_iterator_step
