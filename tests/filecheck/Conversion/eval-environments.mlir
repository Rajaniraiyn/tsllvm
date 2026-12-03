// RUN: %tsllvm emit-mlir %e2e/eval/nested.js | FileCheck %s --check-prefix=NESTED
// RUN: %tsllvm emit-mlir %e2e/eval/parameters.js | FileCheck %s --check-prefix=PARAM
// RUN: %tsllvm emit-mlir %e2e/eval/catch-binding.js | FileCheck %s --check-prefix=CATCH

// NESTED: %new_target = dyn.undefined
// NESTED: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main(%eval_slot{{[0-9]+}}, %new_target)
// NESTED: dyn.home.base %home
// NESTED: dyn.private.get %receiver,
// NESTED: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main(%eval_slot{{[0-9]+}}, %receiver, %home)
// NESTED: dyn.binding.present
// NESTED: dyn.realm.get "other", 0

// PARAM-LABEL: func.func @tsjs_declare_
// PARAM: %[[HOLE:[0-9a-z]+]] = dyn.hole
// PARAM-NEXT: %[[BODY:[0-9a-z]+]] = dyn.cell %[[HOLE]]
// PARAM-NEXT: %[[HOLE2:[0-9a-z]+]] = dyn.hole
// PARAM-NEXT: %[[PARAM:[0-9a-z]+]] = dyn.cell %[[HOLE2]]
// PARAM: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main(%[[PARAM]]) : (!dyn.ref) -> !dyn.value
// PARAM: dyn.load %[[PARAM]]
// PARAM: dyn.binding.present
// PARAM: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main(%[[BODY]], %[[PARAM]])
// PARAM: dyn.throw_error SyntaxError, "Identifier 'value' has already been declared"
// PARAM: %[[PARAM_ARGUMENTS:[0-9a-z]+]] = dyn.string "parameter"
// PARAM-NEXT: dyn.store %[[PARAM_ARGUMENTS]], %eval_slot0

// CATCH: dyn.throw_error SyntaxError, "Identifier 'destructured' has already been declared"
// CATCH: dyn.invoke {{.*}} "read"
// CATCH: dyn.store {{.*}}, %eval_slot1
// CATCH: %[[FUNCTION:[0-9a-z]+]] = dyn.closure @{{.*}}.entry, "error"
// CATCH-NEXT: dyn.store %[[FUNCTION]], %eval_slot0
// CATCH-NEXT: {{.*}} = dyn.load %eval_slot1
