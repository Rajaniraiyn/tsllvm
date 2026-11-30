// RUN: %tsllvm build %e2e/bindings/direct-literal-call.js --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @tsjs_main()
// CHECK-NOT: dyn.closure
// CHECK: func.call @tsjs_closure.1(
// CHECK-NOT: dyn.closure
// CHECK: func.call @tsjs_closure.2(
// CHECK-NOT: dyn.closure
// CHECK: func.call @tsjs_closure.3()
// CHECK: dyn.closure @tsjs_closure.6.entry
// CHECK: dyn.closure @tsjs_closure.7.entry
// CHECK-LABEL: func.func @tsjs_closureWithCapture_{{[0-9]+}}(
// CHECK-NOT: dyn.closure
// CHECK: func.call @tsjs_closure.5({{.*}}) : (!dyn.ref) -> !dyn.value
// CHECK-LABEL: func.func private @tsjs_closure.5(%capture0: !dyn.ref)
