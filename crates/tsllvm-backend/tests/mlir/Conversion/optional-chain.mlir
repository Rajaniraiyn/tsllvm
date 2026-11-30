// RUN: %tsllvm build %e2e/objects/optional-chain.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.is_nullish
// CHECK: cf.cond_br
// CHECK: dyn.invoke_spread
// CHECK: dyn.object.delete
// CHECK: dyn.private.get
// CHECK: dyn.is_nullish
