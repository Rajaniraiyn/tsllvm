// RUN: %tsllvm emit-mlir %e2e/eval/source-bindings.js | FileCheck %s

// CHECK: %[[CODE:[0-9a-z]+]] = dyn.string "return false || 42"
// CHECK-NEXT: dyn.binary seq {{.*}}, %[[CODE]]
// CHECK: cf.cond_br
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0Areturn false || 42\0A}"
// CHECK: dyn.intrinsic.call
// CHECK: dyn.string "var local = 3; local"
// CHECK-NEXT: dyn.binary seq
// CHECK: arith.andi
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main({{.*}}) : (!dyn.ref) -> !dyn.value
// CHECK: dyn.invoke {{.*}} "eval"
