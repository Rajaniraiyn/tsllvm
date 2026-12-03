// RUN: %tsllvm emit-mlir %e2e/eval/object-aliases.js | FileCheck %s

// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main() : () -> !dyn.value
// CHECK: dyn.invoke {{.*}} "indirect"
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0Areturn 24\0A}"
// CHECK: dyn.construct {{.*}} "Build"
// CHECK: dyn.generator.function
// CHECK: dyn.invoke {{.*}} "copy.generate"
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main() : () -> !dyn.value
// CHECK: dyn.invoke {{.*}} "copy.run"
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main({{.*}}) : (!dyn.ref, !dyn.ref) -> !dyn.value
// CHECK: dyn.invoke {{.*}} "eval"
