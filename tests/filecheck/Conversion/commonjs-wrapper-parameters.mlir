// RUN: %tsllvm build %e2e/modules/modules-cjs-wrapper-parameters/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.eval(%wrapper:
// CHECK: %[[REQUIRE_SLOT:[a-z0-9]+]] = dyn.local
// CHECK-NEXT: %[[REQUIRE_KEY:[a-z0-9]+]] = dyn.string "require"
// CHECK-NEXT: %[[REQUIRE:[a-z0-9]+]] = dyn.object.get %wrapper, %[[REQUIRE_KEY]]
// CHECK-NEXT: dyn.store %[[REQUIRE]], %[[REQUIRE_SLOT]]
// CHECK: %[[EXPORTS_KEY:[a-z0-9]+]] = dyn.string "exports"
// CHECK-NEXT: %[[EXPORTS:[a-z0-9]+]] = dyn.object.get %wrapper, %[[EXPORTS_KEY]]
// CHECK-NEXT: dyn.store %[[EXPORTS]],
// CHECK: dyn.load %[[REQUIRE_SLOT]]
// CHECK-LABEL: func.func @mod0.require(
// CHECK: func.call @mod1.load_from(%parent)
