// RUN: %tsllvm build %e2e/control/test262_raw.js --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @tsjs_main()
// CHECK: dyn.print(
// CHECK: dyn.throw_error ReferenceError, "test262MissingBinding is not defined"
