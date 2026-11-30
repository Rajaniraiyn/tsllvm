// RUN: %tsllvm build %e2e/modules/modules-cjs-named/main.mjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod1.import
// CHECK: %[[Z:[a-z0-9]+]] = dyn.string "z"
// CHECK: dyn.object.own_export %result, %[[Z]]
// CHECK: %[[A:[a-z0-9]+]] = dyn.string "a"
// CHECK: dyn.object.own_export %result, %[[A]]
// CHECK: dyn.string "failed"
// CHECK: dyn.string "direct"
// CHECK-NOT: dyn.string "hidden"
// CHECK-LABEL: func.func @mod2.import
// CHECK: dyn.string "left"
// CHECK: dyn.string "right"
