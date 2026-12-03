// RUN: %tsllvm build %e2e/modules/modules-cjs-esm-cycle/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.eval
// CHECK: dyn.module.evaluating
// CHECK: dyn.cjs.executing
// CHECK: dyn.cjs.cycle
// CHECK: dyn.module.require 1, false from
// CHECK-LABEL: func.func @mod0.load_from
// CHECK: dyn.cjs.set_executing %module, %running
// CHECK: func.call @mod0.eval
// CHECK: dyn.cjs.set_executing %module, %stopped
// CHECK-LABEL: func.func @mod1.load
// CHECK: dyn.module.require 1, false
// CHECK-LABEL: func.func @mod4.load()
// CHECK: dyn.module.require 4, false
// CHECK-NOT: func.func @mod4.check_esm_reentry
