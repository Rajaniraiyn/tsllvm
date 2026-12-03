// RUN: %tsllvm emit-mlir %e2e/eval/reflect-apply-source.js | FileCheck %s

// CHECK-LABEL: func.func @tsjs_main(
// CHECK: %[[PRISTINE:[^ ]+]] = dyn.intrinsic.pristine [[REFLECT:[1-9][0-9]*]]
// CHECK-NEXT: %{{[^ ]+}} = dyn.undefined
// CHECK-NEXT: cf.cond_br %[[PRISTINE]],
// CHECK: dyn.realm.get "Reflect"
// CHECK: %[[ORIGINAL:[^ ]+]] = dyn.intrinsic.value [[REFLECT]]
// CHECK: dyn.binary seq {{.*}}, %[[ORIGINAL]]
// CHECK: %[[REQUIRE_LIST:[^ ]+]] = dyn.bool false
// CHECK-NEXT: %[[SNAPSHOT:[^ ]+]] = dyn.intrinsic.call [[SNAPSHOT_APPLY:[0-9]+]] (%[[LIST:[^,]+]], %[[REQUIRE_LIST]])
// CHECK: dyn.intrinsic.call [[MATCH:[0-9]+]] (%[[SNAPSHOT]], {{.*}})
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(x\0A) {\0Areturn x + 1\0A}"
// CHECK: dyn.invoke_spread %[[TARGET:[^,]+]], %[[RECEIVER:[^,]+]], %[[SNAPSHOT]], "Build"
// CHECK: dyn.intrinsic.call [[REFLECT]] (%[[TARGET]], %[[RECEIVER]], %[[LIST]])
// CHECK: dyn.invoke {{.*}}(%[[TARGET]], %[[RECEIVER]], %[[LIST]]) "Reflect.apply"

// CHECK: dyn.string "var shouldNotExist = 1"
// CHECK: dyn.invoke {{.*}} "Reflect.apply"
// CHECK: arith.andi
// CHECK-NEXT: cf.cond_br
// CHECK: %[[ALLOW_NULLISH:[^ ]+]] = dyn.bool true
// CHECK-NEXT: %[[FUNCTION_APPLY_LIST:[^ ]+]] = dyn.intrinsic.call [[SNAPSHOT_APPLY]] ({{.*}}, %[[ALLOW_NULLISH]])
// CHECK: dyn.intrinsic.call [[MATCH]] (%[[FUNCTION_APPLY_LIST]], {{.*}})
// CHECK: dyn.invoke_spread {{.*}}, %[[FUNCTION_APPLY_LIST]], "evaluate"

// CHECK-LABEL: func.func @tsjs_measure_{{[0-9]+}}(
// CHECK: dyn.intrinsic.call [[SNAPSHOT_APPLY]]
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main() : () -> !dyn.value
