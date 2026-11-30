// RUN: %tsllvm build %e2e/objects/legacy-accessors.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.string "__defineGetter__"
// CHECK: dyn.object.get
// CHECK: dyn.string "__defineSetter__"
// CHECK: dyn.object.get
// CHECK: dyn.string "__lookupGetter__"
// CHECK: dyn.object.get
// CHECK: dyn.string "__lookupSetter__"
// CHECK: dyn.object.get
// CHECK: dyn.invoke {{.*}} "child.__lookupGetter__"
// CHECK: dyn.invoke {{.*}} "child.__lookupSetter__"
