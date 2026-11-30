// RUN: %tsllvm build %e2e/bindings/direct-literal-capture.js --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @tsjs_run_{{[0-9]+}}(
// CHECK: %[[CELL:[^ ]+]] = dyn.cell
// CHECK: dyn.closure @tsjs_closure.2.entry
// CHECK-NOT: dyn.closure @tsjs_closure.3.entry
// CHECK: dyn.store {{.*}}, %[[CELL]]
// CHECK: func.call @tsjs_closure.3(%[[CELL]], {{.*}}) : (!dyn.ref, !dyn.value) -> !dyn.value
// CHECK-LABEL: func.func private @tsjs_closure.3(%capture0: !dyn.ref,
// CHECK-NOT: dyn.capture
// CHECK: dyn.closure @tsjs_closure.4.entry{{.*}}(%capture0)
// CHECK-LABEL: func.func @tsjs_closure.4(%self: !dyn.value)
