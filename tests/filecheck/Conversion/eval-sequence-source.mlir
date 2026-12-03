// RUN: %tsllvm emit-mlir %e2e/eval/sequence-source.js | FileCheck %s

// CHECK-LABEL: func.func @tsjs_main(
// CHECK: dyn.global_ref @g_originalEval_
// CHECK: %[[RECEIVER:[^ ]+]] = dyn.realm.get "globalThis"
// CHECK: %[[KEY:[^ ]+]] = dyn.string "eval"
// CHECK-NOT: {{^ *\^bb}}
// CHECK: %[[EVAL:[^ ]+]] = dyn.object.get %[[RECEIVER]], %[[KEY]]
// CHECK: dyn.invoke {{.*}} "changeEval"
// CHECK: %[[SOURCE:[^ ]+]] = dyn.string "21 * 2"
// CHECK: dyn.binary seq %[[EVAL]], {{.*}}
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main() : () -> !dyn.value
// CHECK: dyn.invoke %[[EVAL]], %[[RECEIVER]](%[[SOURCE]]) "globalThis.eval"

// CHECK: %[[BUILD:[^ ]+]] = dyn.check_init {{.*}}, "Build"
// CHECK: dyn.invoke {{.*}} "changeConstructor"
// CHECK: dyn.binary seq %[[BUILD]], {{.*}}
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(x\0A) {\0Areturn x + 1\0A}"
// CHECK: dyn.construct %[[BUILD]]({{.*}}) "Build"
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0Anull\0A}"

// CHECK-LABEL: func.func @tsjs_direct_{{[0-9]+}}(
// CHECK: dyn.unary inc
// CHECK: dyn.store
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main({{.*}}) : (!dyn.ref, !dyn.ref) -> !dyn.value
// CHECK: dyn.unary inc
// CHECK: arith.andi
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main({{.*}}) : (!dyn.ref, !dyn.ref) -> !dyn.value
// CHECK: dyn.invoke_spread {{.*}}, "eval"
