// RUN: %tsllvm build %e2e/arrays/registry_species_and_iterators.js --emit=dyn -o - | FileCheck %s
// CHECK: dyn.realm.get "Array", 0
// CHECK: dyn.object.get
// CHECK: dyn.array.method
// CHECK: dyn.array.invoke
// CHECK: dyn.iterator.open
// CHECK: dyn.iterator.step
