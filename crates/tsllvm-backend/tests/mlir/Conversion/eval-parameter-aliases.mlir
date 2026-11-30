// RUN: %tsllvm emit-mlir %e2e/eval/parameter-aliases.js | FileCheck %s

// CHECK-LABEL: func.func @tsjs_closure.1(
// CHECK: %[[ACTUAL:.*]] = dyn.check_init {{.*}}, "text"
// CHECK: dyn.binary seq %[[CALLEE:[^,]+]], {{.*}}
// CHECK: dyn.binary seq %[[ACTUAL]], {{.*}}
// CHECK: arith.andi
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main() : () -> !dyn.value
// CHECK: dyn.invoke %[[CALLEE]], {{.*}}(%[[ACTUAL]]) "evaluate"

// CHECK-LABEL: func.func @tsjs_direct_{{[0-9]+}}(
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main({{.*}}) : (!dyn.ref, !dyn.ref) -> !dyn.value
// CHECK: dyn.invoke {{.*}} "eval"
// CHECK: dyn.binding.present

// CHECK-LABEL: func.func @tsjs_build_{{[0-9]+}}(
// CHECK: dyn.intrinsic.call {{[0-9]+}} (%[[CONSTRUCTOR:[^)]+]])
// CHECK: cf.cond_br
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function* anonymous(x\0A) {\0Ayield x + 4\0A}"
// CHECK: dyn.generator.function
// CHECK: dyn.invoke %[[CONSTRUCTOR]], {{.*}} "make"
