// RUN: %tsllvm emit-mlir %e2e/eval/spread.js | FileCheck %s

// CHECK: dyn.array.spread %[[LIST:[0-9a-z]+]], {{.*}} "@call source"
// CHECK: dyn.intrinsic.call {{[0-9]+}} (%[[LIST]],
// CHECK: arith.andi
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(value\0A) {\0Areturn value + 3\0A}"
// CHECK: dyn.construct_spread {{.*}}, %[[LIST]], "Build"
// CHECK: dyn.generator.function
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main() : () -> !dyn.value
// CHECK: dyn.invoke_spread {{.*}} "indirect"
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main({{.*}}) : (!dyn.ref) -> !dyn.value
// CHECK: dyn.invoke_spread {{.*}} "eval"
