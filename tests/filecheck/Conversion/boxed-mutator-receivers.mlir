// RUN: %tsllvm build %e2e/arrays/boxed-mutator-receivers.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "Array", 0
// CHECK: dyn.string "push"
// CHECK: dyn.string "unshift"
// CHECK: dyn.string "pop"
// CHECK: dyn.string "shift"
// CHECK: dyn.string "splice"
// CHECK: dyn.string "reverse"
// CHECK: dyn.string "sort"
// CHECK: dyn.string "copyWithin"
// CHECK: dyn.string "fill"
// CHECK: dyn.invoke
