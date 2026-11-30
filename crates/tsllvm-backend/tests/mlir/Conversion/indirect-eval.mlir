// RUN: %tsllvm emit-mlir %e2e/eval/indirect.js | FileCheck %s

// CHECK: dyn.realm.get "globalThis", 0
// CHECK: dyn.binary seq
// CHECK: cf.cond_br
// CHECK: func.call @[[EVAL:tsjs_eval\.[0-9]+\.tsjs_main]]() : () -> !dyn.value
// CHECK: dyn.is_exception
// CHECK: dyn.invoke
// CHECK: dyn.realm.get "__tsllvmEvalVar", 1
// CHECK: dyn.throw_error SyntaxError, "Illegal return statement"
// CHECK: dyn.throw_error SyntaxError, "Identifier 'x' has already been declared"
// CHECK: func.func @[[EVAL]]() -> !dyn.value
// CHECK: dyn.local
// CHECK: dyn.store
// CHECK: dyn.load
// CHECK: return {{.*}} : !dyn.value
// CHECK: dyn.closure @{{.*}}.entry, "__tsllvmEvalFunction"
// CHECK: dyn.realm.get "__tsllvmEvalVar", 0
