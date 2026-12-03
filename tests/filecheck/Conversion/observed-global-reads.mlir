// RUN: %tsllvm build %e2e/bindings/observed-global-reads.mjs --emit=dyn -o - | FileCheck %s
// RUN: %tsllvm build %e2e/bindings/observed-global-reads.mjs --script --emit=dyn -o - | FileCheck %s

// CHECK: dyn.realm.get "installedConformanceBinding", 1
// CHECK: dyn.realm.get "installedConformanceBinding", 0
// CHECK: dyn.realm.get "installedConformanceBinding", 1
// CHECK: dyn.realm.get "installedConformanceBinding", 0
// CHECK: dyn.realm.get "installedConformanceBinding", 0
