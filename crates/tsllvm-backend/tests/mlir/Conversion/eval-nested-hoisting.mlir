// RUN: %tsllvm emit-mlir %e2e/eval/nested-hoisting.js | FileCheck %s

// CHECK-LABEL: func.func @tsjs_eval.{{[0-9]+}}.tsjs_main(%eval_slot0: !dyn.ref, %eval_slot1: !dyn.ref)
// CHECK: %[[PENDING:[0-9a-z]+]] = dyn.load %eval_slot0
// CHECK-NEXT: dyn.binding.present %[[PENDING]]
// CHECK: dyn.store {{.*}}, %eval_slot0
// CHECK: dyn.store {{.*}}, %eval_slot0
// CHECK: dyn.load %eval_slot1
// CHECK: dyn.store {{.*}}, %eval_slot1

// CHECK: dyn.store {{.*}}, %eval_slot0
// CHECK: dyn.check_init {{.*}}, "outer"
// CHECK: dyn.throw_error SyntaxError, "Identifier 'local' has already been declared"
// CHECK: dyn.throw_error SyntaxError, "Identifier 'inner' has already been declared"
