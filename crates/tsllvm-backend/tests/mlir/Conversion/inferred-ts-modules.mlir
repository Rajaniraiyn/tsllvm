// RUN: %tsllvm build %e2e/modules/modules-inferred-ts/main.mts --emit=dyn -o - | FileCheck %s
//
// CHECK-LABEL: func.func @mod0.eval
// CHECK: dyn.global_ref @[[VALUE:mod1.binding[0-9]+]]
// CHECK: dyn.check_init {{.*}}, "value"
// CHECK: dyn.global_ref @mod2.default
// CHECK: dyn.global @[[VALUE]] {lexical}
