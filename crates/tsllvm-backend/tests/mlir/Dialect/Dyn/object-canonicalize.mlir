// RUN: tsllvm-opt %s --canonicalize | FileCheck %s

// CHECK-LABEL: func.func @fold_literal(
// CHECK-SAME: %[[LEFT:[^:]+]]: !dyn.value, %[[RIGHT:[^:]+]]: !dyn.value
func.func @fold_literal(%a: !dyn.value, %b: !dyn.value) -> !dyn.value {
  %key = dyn.string "a"
  %o = dyn.object.new
  %first = dyn.object.define %o, %key, %a, 0
  %second = dyn.object.define %first, %key, %b, 0
  %read = dyn.object.get %second, %key
  // CHECK-NOT: dyn.object.
  // CHECK: return %[[RIGHT]]
  return %read : !dyn.value
}

// CHECK-LABEL: func.func @preserve_escaped_literal(
func.func @preserve_escaped_literal(%a: !dyn.value) -> !dyn.value {
  %key = dyn.string "a"
  // CHECK: dyn.object.new
  %o = dyn.object.new
  // CHECK: dyn.object.define
  %defined = dyn.object.define %o, %key, %a, 0
  dyn.print(%defined)
  // CHECK: dyn.object.get
  %read = dyn.object.get %defined, %key
  return %read : !dyn.value
}
