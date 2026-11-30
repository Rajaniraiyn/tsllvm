// RUN: %tsllvm build %e2e/strings/annex-b-html.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.invoke {{.*}} "body.anchor"
// CHECK: dyn.invoke {{.*}} "body.bold"
// CHECK: dyn.invoke {{.*}} "body.fontcolor"
// CHECK: dyn.invoke {{.*}} "body.link"
