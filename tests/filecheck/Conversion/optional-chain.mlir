// RUN: %tsllvm build %e2e/objects/optional-chain.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.is_nullish
// CHECK: cf.cond_br
// CHECK: dyn.invoke_spread
// CHECK: dyn.object.delete
// CHECK: dyn.private.get
// CHECK: dyn.is_nullish

// CHECK-LABEL: func.func @tsjs_readMember_
// CHECK: dyn.store %arg0, %[[SLOT:v[0-9]+]]
// CHECK: %[[BASE:v[0-9]+]] = dyn.load %[[SLOT]]
// CHECK-NEXT: %[[NULLISH:v[0-9]+]] = dyn.is_nullish %[[BASE]]
// CHECK-NEXT: cf.cond_br %[[NULLISH]], [[SHORT:\^bb[0-9]+]], [[ACCESS:\^bb[0-9]+]]
// CHECK-NEXT: [[ACCESS]]:
// CHECK-NOT: {{^ *\^bb}}
// CHECK: %[[KEY:v[0-9]+]] = func.call @tsjs_key_
// CHECK: dyn.object.get %[[BASE]], %[[KEY]]
// CHECK: [[SHORT]]:
// CHECK-NEXT: %{{.*}} = dyn.undefined
// CHECK: %[[ORDINARY_BASE:v[0-9]+]] = dyn.load %[[SLOT]]
// CHECK-NOT: {{^ *\^bb}}
// CHECK: %[[ORDINARY_KEY:v[0-9]+]] = func.call @tsjs_key_
// CHECK: dyn.object.get %[[ORDINARY_BASE]], %[[ORDINARY_KEY]]
