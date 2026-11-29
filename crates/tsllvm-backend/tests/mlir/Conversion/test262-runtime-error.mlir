// RUN: target/ci/tsllvm emit-mlir tests/e2e/test262_raw.js | FileCheck %s

// CHECK-LABEL: func.func @tsjs_main()
// CHECK: dyn.print(
// CHECK: dyn.throw_error ReferenceError, "test262MissingBinding is not defined"
