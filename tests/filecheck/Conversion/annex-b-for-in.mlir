// RUN: %tsllvm build %e2e/control/annex-b-for-in.js --emit=dyn -o - | FileCheck %s

// CHECK: %[[INITIAL:v[0-9]+]] = func.call @tsjs_initialize_
// CHECK: dyn.store %[[INITIAL]],
// CHECK: dyn.for_in
// CHECK: dyn.for_in.next
// CHECK: dyn.closure {{.*}}, "named",
// CHECK: dyn.store
// CHECK: dyn.for_in
