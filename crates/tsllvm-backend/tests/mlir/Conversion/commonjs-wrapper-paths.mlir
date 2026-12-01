// RUN: %tsllvm build %e2e/modules/modules-cjs-wrapper-paths/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.require
// CHECK: dyn.string "{{[^"]*}}/modules-cjs-wrapper-paths/peer.cjs"
// CHECK: func.call @mod1.load_from
// CHECK: dyn.string "./peer.cjs"
// CHECK: func.call @mod1.load_from
// CHECK-LABEL: func.func @mod0.resolve
// CHECK: dyn.string "{{[^"]*}}/modules-cjs-wrapper-paths/main.cjs"
// CHECK: dyn.string "{{[^"]*}}/modules-cjs-wrapper-paths/peer.cjs"
