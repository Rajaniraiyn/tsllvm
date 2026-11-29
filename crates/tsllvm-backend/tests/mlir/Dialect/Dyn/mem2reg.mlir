// RUN: tsllvm-opt %s --mem2reg | FileCheck %s --implicit-check-not=dyn.local --implicit-check-not=dyn.load --implicit-check-not=dyn.store

// CHECK-LABEL: func.func @lexical
// CHECK-SAME: (%[[COND:.*]]: i1, %[[INIT:.*]]: !dyn.value)
func.func @lexical(%cond: i1, %init: !dyn.value) -> !dyn.value {
  %slot = dyn.local
  // CHECK: %[[HOLE:.*]] = dyn.hole
  %hole = dyn.hole
  dyn.store %hole, %slot
  // CHECK: cf.cond_br %[[COND]], ^[[WRITE:bb[0-9]+]], ^[[JOIN:bb[0-9]+]](%[[HOLE]] : !dyn.value)
  cf.cond_br %cond, ^write, ^join
^write:
  dyn.store %init, %slot
  // CHECK: cf.br ^[[JOIN]](%[[INIT]] : !dyn.value)
  cf.br ^join
^join:
  // CHECK: ^[[JOIN]](%[[REACHING:.*]]: !dyn.value):
  %value = dyn.load %slot
  // CHECK-NEXT: %[[CHECKED:.*]] = dyn.check_init %[[REACHING]], "x"
  %checked = dyn.check_init %value, "x"
  // CHECK-NEXT: return %[[CHECKED]]
  return %checked : !dyn.value
}

// CHECK-LABEL: func.func @uninitialized
func.func @uninitialized() -> !dyn.value {
  %slot = dyn.local
  %value = dyn.load %slot
  // CHECK: %[[UNDEF:.*]] = dyn.undefined
  // CHECK-NEXT: return %[[UNDEF]]
  return %value : !dyn.value
}
