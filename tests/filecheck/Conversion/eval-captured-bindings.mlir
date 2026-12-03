// RUN: %tsllvm emit-mlir %e2e/eval/module-bindings/main.mjs | FileCheck %s --check-prefix=MODULE
// RUN: %tsllvm emit-mlir %e2e/eval/name-binding.js | FileCheck %s --check-prefix=SELF

// MODULE: %[[SLOT:[0-9a-z]+]] = dyn.global_ref @mod1.binding{{[0-9]+}}
// MODULE-NOT: {{^ *\^bb}}
// MODULE: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main(%[[SLOT]]) : (!dyn.ref) -> !dyn.value
// MODULE: func.call @mod1.namespace.get()
// MODULE: dyn.check_init {{.*}}, "imported"
// MODULE: dyn.throw_error TypeError, "Assignment to constant variable."
// MODULE: dyn.check_init {{.*}}, "alias"

// SELF: %[[NAME:[0-9a-z]+]] = dyn.cell %self
// SELF-NOT: {{^ *\^bb}}
// SELF: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main(%[[NAME]]) : (!dyn.ref) -> !dyn.value
// SELF: dyn.closure @tsjs_eval.{{[0-9]+}}.tsjs_closure.1.entry, "", "() => inside", 0, false (%eval_slot0)
// SELF: dyn.throw_error TypeError, "Assignment to constant variable."
