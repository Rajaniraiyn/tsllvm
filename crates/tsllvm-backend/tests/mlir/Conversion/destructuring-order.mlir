// RUN: %tsllvm emit-mlir %e2e/bindings/destructuring-order.js | FileCheck %s

// CHECK-LABEL: func.func @tsjs_arrayPatterns_
// CHECK: [[BIND_ITER:%v[0-9]+]] = dyn.iterator.open
// CHECK: dyn.iterator.step [[BIND_ITER]], 0
// CHECK: dyn.iterator.step [[BIND_ITER]], 1
// CHECK: dyn.iterator.close [[BIND_ITER]]
// CHECK: [[ASSIGN_ITER:%v[0-9]+]] = dyn.iterator.open
// CHECK: dyn.iterator.step [[ASSIGN_ITER]], 0
// CHECK: dyn.string "array target"
// CHECK: dyn.iterator.step [[ASSIGN_ITER]], 1
// CHECK: dyn.string "array default"
// CHECK: dyn.string "array rest"
// CHECK: dyn.iterator.collect [[ASSIGN_ITER]]
// CHECK: dyn.iterator.close_abrupt [[ASSIGN_ITER]]

// CHECK-LABEL: func.func @tsjs_objectPatterns_
// CHECK: [[BIND_KEY:%v[0-9]+]] = dyn.property.key
// CHECK: dyn.object.get {{%v[0-9]+}}, [[BIND_KEY]]
// CHECK: dyn.string "binding default"
// CHECK: dyn.object.copy_data_properties {{%v[0-9]+}}, {{%v[0-9]+}}([[BIND_KEY]])
// CHECK: [[ASSIGN_KEY:%v[0-9]+]] = dyn.property.key
// CHECK: dyn.string "object target"
// CHECK: dyn.object.get {{%v[0-9]+}}, [[ASSIGN_KEY]]
// CHECK: dyn.string "object default"
// CHECK: dyn.string "object rest"
// CHECK: dyn.object.copy_data_properties {{%v[0-9]+}}, {{%v[0-9]+}}([[ASSIGN_KEY]])
// CHECK: dyn.string "shorthand default"
