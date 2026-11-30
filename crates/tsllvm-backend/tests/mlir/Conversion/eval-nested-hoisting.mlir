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

// CHECK: %[[CAPTURED_SOURCE:[0-9a-z]+]] = dyn.string "var captured = 33"
// CHECK-NEXT: dyn.binary seq {{.*}}, %[[CAPTURED_SOURCE]]
// CHECK: %[[SHADOWED_SOURCE:[0-9a-z]+]] = dyn.string "var inner = 17"
// CHECK-NEXT: dyn.binary seq {{.*}}, %[[SHADOWED_SOURCE]]
// CHECK: %[[CHANGED_SOURCE:[0-9a-z]+]] = dyn.string "var unobserved = 42"
// CHECK-NEXT: dyn.binary seq {{.*}}, %[[CHANGED_SOURCE]]

// CHECK: dyn.string "27"
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main()
// CHECK: %[[GEN_SOURCE:[0-9a-z]+]] = dyn.string "yield 71"
// CHECK-NEXT: dyn.binary seq {{.*}}, %[[GEN_SOURCE]]
// CHECK: dyn.closure @tsjs_dynamic.{{[0-9]+}}.tsjs_closure.1.entry, "anonymous", "function* anonymous(
// CHECK-NEXT: {{.*}} = dyn.generator.function
