// RUN: %tsllvm build %e2e/arrays/atomics-access.js --emit=dyn -o - | FileCheck %s
// RUN: { ! %tsllvm emit-mlir "$(dirname %s)/Inputs/atomics-wait.js"; } 2>&1 | FileCheck %s --check-prefix=UNSUPPORTED

// CHECK: dyn.intrinsic.pristine
// CHECK: dyn.intrinsic.call
// CHECK: dyn.realm.get "Atomics", 0
// CHECK: dyn.string "load"
// UNSUPPORTED: not supported yet: Atomics.waitAsync
