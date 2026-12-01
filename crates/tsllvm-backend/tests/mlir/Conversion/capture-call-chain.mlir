// RUN: %tsllvm emit-mlir %e2e/bindings/capture-call-chain.js | FileCheck %s

// CHECK-LABEL: func.func @tsjs_run_{{[0-9]+}}(
// CHECK: dyn.closure @tsjs_entry_{{[0-9]+}}.entry
// CHECK: dyn.closure @[[MIDDLE:tsjs_middle_[0-9]+]].entry
// CHECK: dyn.closure @[[LEAF:tsjs_leaf_[0-9]+]].entry
// CHECK-LABEL: func.func @tsjs_entry_{{[0-9]+}}(%self: !dyn.value)
// CHECK: %[[MIDDLE_REF:[^ ]+]] = dyn.capture %self, 0
// CHECK: %[[MIDDLE_OBJ:[^ ]+]] = dyn.load %[[MIDDLE_REF]]
// CHECK: func.call @[[MIDDLE]](%[[MIDDLE_OBJ]])
// CHECK-LABEL: func.func @tsjs_middle_{{[0-9]+}}(%self: !dyn.value)
// CHECK: %[[LEAF_REF:[^ ]+]] = dyn.capture %self, 0
// CHECK: dyn.closure @tsjs_invoke_{{[0-9]+}}.entry{{.*}}(%[[LEAF_REF]])
// CHECK-LABEL: func.func @tsjs_invoke_{{[0-9]+}}(%self: !dyn.value)
// CHECK: %[[CAPTURE:[^ ]+]] = dyn.capture %self, 0
// CHECK: %[[LEAF_OBJ:[^ ]+]] = dyn.load %[[CAPTURE]]
// CHECK: func.call @[[LEAF]](%[[LEAF_OBJ]])
