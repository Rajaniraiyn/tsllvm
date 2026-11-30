// RUN: %tsllvm build %e2e/modules/modules-cjs-resolve/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.open
// CHECK: dyn.closure @cjs.resolve, "resolve",
// CHECK-LABEL: func.func @cjs.resolve
// CHECK: dyn.cjs.validate_resolve
// CHECK: func.call @mod0.resolve(%module, %specifier)
// CHECK-LABEL: func.func @mod0.resolve
// CHECK: dyn.cjs.missing %module, %specifier
// CHECK: dyn.string "./opaque.node"
// CHECK: dyn.string "{{.*}}/opaque.node"
// CHECK-NOT: func.call
// CHECK-LABEL: func.func @cjs.prototype.get
