// RUN: tsllvm-opt %s --canonicalize | FileCheck %s

// Pure constants with no uses are removed. dyn.binary may run user code, so it stays.
// CHECK-LABEL: func.func @dce
func.func @dce(%a: !dyn.value, %b: !dyn.value) {
  // CHECK-NOT: dyn.undefined
  %u = dyn.undefined
  // CHECK: dyn.binary add
  %r = dyn.binary add %a, %b
  return
}

// CHECK-LABEL: func.func @nullish_constants
func.func @nullish_constants() -> (i1, i1, i1, i1, i1, i1) {
  %null = dyn.null
  %undefined = dyn.undefined
  %hole = dyn.hole
  %false = dyn.bool false
  %zero = dyn.number -0.0
  %empty = dyn.string ""
  %a = dyn.is_nullish %null
  %b = dyn.is_nullish %undefined
  %c = dyn.is_nullish %hole
  %d = dyn.is_nullish %false
  %e = dyn.is_nullish %zero
  %f = dyn.is_nullish %empty
  // CHECK-DAG: %[[TRUE:.*]] = arith.constant true
  // CHECK-DAG: %[[FALSE:.*]] = arith.constant false
  // CHECK-NEXT: return %[[TRUE]], %[[TRUE]], %[[FALSE]], %[[FALSE]], %[[FALSE]], %[[FALSE]]
  return %a, %b, %c, %d, %e, %f : i1, i1, i1, i1, i1, i1
}

// CHECK-LABEL: func.func @truthy_constants
func.func @truthy_constants() -> (i1, i1, i1, i1) {
  %nan = dyn.number 0x7FF8000000000000
  %zero = dyn.number -0.0
  %inf = dyn.number 0x7FF0000000000000
  %nul = dyn.string "\00"
  %a = dyn.truthy %nan
  %b = dyn.truthy %zero
  %c = dyn.truthy %inf
  %d = dyn.truthy %nul
  // CHECK-DAG: %[[TRUE:.*]] = arith.constant true
  // CHECK-DAG: %[[FALSE:.*]] = arith.constant false
  // CHECK-NEXT: return %[[FALSE]], %[[FALSE]], %[[TRUE]], %[[TRUE]]
  return %a, %b, %c, %d : i1, i1, i1, i1
}
