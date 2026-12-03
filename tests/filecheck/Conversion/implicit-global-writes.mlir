// RUN: %tsllvm build %e2e/bindings/implicit-global-writes.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.tsjs_install_
// CHECK: %[[NAME:[a-z0-9]+]] = dyn.string "installedImplicitBinding"
// CHECK: %[[SLOPPY:[a-z0-9]+]] = dyn.bool false
// CHECK: dyn.intrinsic.call {{[0-9]+}} (%[[NAME]], {{[^,]+}}, %[[SLOPPY]])
// CHECK-LABEL: func.func @mod0.tsjs_read_
// CHECK: dyn.realm.get "installedImplicitBinding", 0
// CHECK-LABEL: func.func @mod0.tsjs_updateStrict_
// CHECK: dyn.realm.get "installedImplicitBinding", 0
// CHECK: %[[STRICT:[a-z0-9]+]] = dyn.bool true
// CHECK: dyn.intrinsic.call {{[0-9]+}} ({{[^,]+}}, {{[^,]+}}, %[[STRICT]])
