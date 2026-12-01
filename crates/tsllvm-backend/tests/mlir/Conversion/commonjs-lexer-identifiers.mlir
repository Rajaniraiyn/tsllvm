// RUN: %tsllvm build %e2e/modules/modules-cjs-lexer-identifiers/main.mjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod1.import
// CHECK: %[[FIRST:[a-z0-9]+]] = dyn.string "first"
// CHECK-NEXT: dyn.object.own_export %result, %[[FIRST]]
// CHECK: %[[TAIL:[a-z0-9]+]] = dyn.string "tail"
// CHECK-NEXT: dyn.object.own_export %result, %[[TAIL]]
// CHECK-LABEL: func.func @mod2.import
// CHECK: %[[PREFIX:[a-z0-9]+]] = dyn.string "esc"
// CHECK-NEXT: dyn.object.own_export %result, %[[PREFIX]]
// CHECK-NOT: dyn.object.own_export
// CHECK-LABEL: func.func @mod3.import
// CHECK: %[[VALUE:[a-z0-9]+]] = dyn.string "first"
// CHECK-NEXT: dyn.object.own_export %result, %[[VALUE]]
// CHECK-NOT: dyn.object.own_export
// CHECK: dyn.global @cjs.cache
