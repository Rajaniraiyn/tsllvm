// RUN: %tsllvm build %e2e/strings/uri.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "encodeURI", 0
// CHECK: dyn.invoke {{.*}} "encodeURI"
// CHECK: dyn.realm.get "encodeURIComponent", 0
// CHECK: dyn.invoke {{.*}} "encodeURIComponent"
// CHECK: dyn.realm.get "decodeURI", 0
// CHECK: dyn.invoke {{.*}} "decodeURI"
// CHECK: dyn.realm.get "decodeURIComponent", 0
// CHECK: dyn.invoke {{.*}} "decodeURIComponent"
