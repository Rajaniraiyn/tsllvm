// RUN: %tsllvm emit-mlir %e2e/eval/direct.js | FileCheck %s

// CHECK: func.call @[[SLOPPY:tsjs_eval\.[0-9]+\.tsjs_main]]({{.*}}) : (!dyn.ref, !dyn.ref) -> !dyn.value
// CHECK: dyn.throw_error SyntaxError, "Identifier 'value' has already been declared"
// CHECK: func.call @[[TARGET:tsjs_eval\.[0-9]+\.tsjs_main]]({{.*}}, %new_target) : (!dyn.ref, !dyn.value) -> !dyn.value
// CHECK: func.call @[[SUPER:tsjs_eval\.[0-9]+\.tsjs_main]]({{.*}}, %lexthis, %new_target, %self)
// CHECK: func.func @[[SLOPPY]](%eval_slot0: !dyn.ref, %eval_slot1: !dyn.ref)
// CHECK: dyn.load %eval_slot0
// CHECK: dyn.store {{.*}}, %eval_slot0
// CHECK: dyn.closure @{{.*}}.entry, "", "() => saved", 0, false (%eval_slot0) : (!dyn.ref) -> !dyn.value
// CHECK: dyn.check_init {{.*}}, "later"
// CHECK: func.func @[[TARGET]](%eval_slot0: !dyn.ref, %new_target: !dyn.value)
// CHECK: dyn.binary seq %new_target,
// CHECK: func.func @[[SUPER]](%eval_slot0: !dyn.ref, %lexthis: !dyn.ref, %new_target: !dyn.value, %ctor: !dyn.value)
// CHECK: dyn.super.call {{.*}}, %ctor, %new_target, %lexthis
