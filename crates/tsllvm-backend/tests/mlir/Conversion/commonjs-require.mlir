// RUN: %tsllvm build %e2e/modules/modules-cjs-require/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.require
// CHECK: dyn.string "./first.cjs"
// CHECK: func.call @mod1.load
// CHECK: dyn.string "./second.cjs"
// CHECK: func.call @mod2.load
// CHECK: dyn.string "./method.cjs"
// CHECK: func.call @mod3.load
// CHECK: dyn.string "./forwarded.cjs"
// CHECK: func.call @mod4.load
// CHECK: dyn.throw_error EvalError, "require() specifier is outside the closed-world build"
