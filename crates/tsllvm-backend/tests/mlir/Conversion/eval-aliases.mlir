// RUN: %tsllvm emit-mlir %e2e/eval/aliases.js | FileCheck %s

// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(x\0A) {\0Areturn x + 2\0A}"
// CHECK: dyn.invoke {{.*}} "Constructor"
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function* anonymous(x\0A) {\0Ayield x * 3\0A}"
// CHECK: dyn.generator.function
// CHECK: dyn.invoke {{.*}} "Generator.call"
// CHECK: dyn.invoke {{.*}} "Build.call"
// CHECK: arith.andi
// CHECK: %[[LIST:[0-9a-z]+]] = dyn.intrinsic.call {{[0-9]+}} ({{.*}})
// CHECK: dyn.intrinsic.call {{[0-9]+}} (%[[LIST]],
// CHECK: func.call @tsjs_eval.{{[0-9]+}}.tsjs_main() : () -> !dyn.value
// CHECK: dyn.invoke_spread {{.*}}, %[[LIST]], "indirect"
// CHECK: dyn.invoke {{.*}} "indirect.apply"
// CHECK: dyn.realm.get "local", 1
