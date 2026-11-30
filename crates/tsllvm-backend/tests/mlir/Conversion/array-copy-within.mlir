// RUN: %tsllvm build %e2e/arrays/copy-within.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.array.method
// CHECK: dyn.array.invoke {{.*}} "source.copyWithin"
