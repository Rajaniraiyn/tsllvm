// RUN: %tsllvm build %e2e/modules/modules-inferred-ts/main.mts --emit=dyn -o - | FileCheck %s
//
// CHECK-LABEL: func.func @mod0.eval
// CHECK: dyn.global_ref @[[VALUE:mod1.binding[0-9]+]]
// CHECK: dyn.check_init {{.*}}, "value"
// CHECK: dyn.global_ref @mod2.default
// CHECK: dyn.global_ref @[[CURRENT:mod3.binding[0-9]+]]
// CHECK: dyn.check_init {{.*}}, "current"
// CHECK: dyn.global @[[VALUE]] {lexical}
// CHECK: dyn.global @[[CURRENT]] {lexical}
// CHECK-LABEL: func.func @mod3.eval
// CHECK: dyn.global_ref @[[VALUE]]
// CHECK: dyn.check_init {{.*}}, "value"
// CHECK: dyn.global_ref @[[CURRENT]]
