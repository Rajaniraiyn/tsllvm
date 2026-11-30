// RUN: %tsllvm build %e2e/strings/annex-b-escape.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "escape", 0
// CHECK: dyn.realm.get "unescape", 0
// CHECK: dyn.realm.get "escape", 0
// CHECK: dyn.invoke {{.*}} "escape"
// CHECK: dyn.realm.get "unescape", 0
// CHECK: dyn.invoke {{.*}} "unescape"
