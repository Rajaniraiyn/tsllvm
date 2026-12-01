// RUN: %tsllvm build %e2e/modules/modules-cjs-directory-request/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.require
// CHECK: dyn.string "./file/."
// CHECK: dyn.cjs.missing
// CHECK-LABEL: func.func @mod0.resolve
// CHECK: dyn.string "./folder#literal.js/"
// CHECK: dyn.cjs.missing
