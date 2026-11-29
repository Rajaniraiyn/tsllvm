// RUN: tsllvm-opt %s --canonicalize --cse | FileCheck %s

dyn.global @binding

// CHECK-LABEL: func.func @effects
func.func @effects(%value: !dyn.value) {
  %ref = dyn.global_ref @binding
  // CHECK: %[[BEFORE:.*]] = dyn.load
  %before = dyn.load %ref
  %duplicate = dyn.load %ref
  // CHECK-NEXT: dyn.print(%[[BEFORE]], %[[BEFORE]])
  dyn.print(%before, %duplicate)
  // CHECK-NEXT: dyn.store
  dyn.store %value, %ref
  // CHECK-NEXT: %[[AFTER:.*]] = dyn.load
  %after = dyn.load %ref
  // CHECK-NEXT: dyn.unary plus
  %unused = dyn.unary plus %value
  // CHECK-NEXT: %[[LATER:.*]] = dyn.load
  %later = dyn.load %ref
  // CHECK-NEXT: dyn.print(%[[AFTER]], %[[LATER]])
  dyn.print(%after, %later)
  // CHECK-NEXT: dyn.throw_error TypeError, "stop"
  dyn.throw_error TypeError, "stop"
  return
}
