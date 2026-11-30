// RUN: %tsllvm build %e2e/regexp/escape.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "RegExp", 0
// CHECK: dyn.string "escape"
// CHECK: dyn.object.get
// CHECK: dyn.invoke {{.*}} "RegExp.escape"
