// RUN: %tsllvm build %e2e/strings/tagged-templates.js --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/strings/tagged-templates.js --emit=dyn -o - | FileCheck %s --check-prefix=TARGET

// CHECK: llvm.call @tsllvm_rt_builtin_template_object
// CHECK: llvm.call @tsllvm_rt_invoke

// TARGET: func.call @tsjs_atSite_
// TARGET: %[[TAG_KEY:v[0-9]+]] = dyn.string "tag"
// TARGET-NOT: {{^ *\^bb}}
// TARGET: %[[TAG:v[0-9]+]] = dyn.object.get %[[TAG_RECEIVER:v[0-9]+]], %[[TAG_KEY]]
// TARGET: dyn.invoke %[[TAG]], %[[TAG_RECEIVER]]({{.*}}) "receiver.tag"
// TARGET: %[[CALL_KEY:v[0-9]+]] = dyn.string "tag"
// TARGET-NOT: {{^ *\^bb}}
// TARGET: %[[CALL:v[0-9]+]] = dyn.object.get %[[RECEIVER:v[0-9]+]], %[[CALL_KEY]]
// TARGET: dyn.invoke %[[CALL]], %[[RECEIVER]]({{.*}}) "receiver.tag"
// TARGET: %[[SPREAD_KEY:v[0-9]+]] = dyn.string "tag"
// TARGET-NOT: {{^ *\^bb}}
// TARGET: %[[SPREAD:v[0-9]+]] = dyn.object.get %[[SPREAD_RECEIVER:v[0-9]+]], %[[SPREAD_KEY]]
// TARGET: dyn.array.spread
// TARGET: dyn.invoke_spread %[[SPREAD]], %[[SPREAD_RECEIVER]], {{.*}}, "receiver.tag"
