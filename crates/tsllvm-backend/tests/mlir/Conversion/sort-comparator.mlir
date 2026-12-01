// RUN: %tsllvm build %e2e/arrays/sort-comparator.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.array.invoke {{.*}} "array.toSorted"
// CHECK: dyn.array.invoke {{.*}} "typed.toSorted"
// CHECK: dyn.array.invoke {{.*}} "array.sort"
// CHECK: dyn.array.invoke {{.*}} "typed.sort"
// CHECK: dyn.invoke {{.*}} "Reflect.apply"
