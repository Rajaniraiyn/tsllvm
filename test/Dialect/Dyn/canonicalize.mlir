// RUN: tsllvm-opt %s --canonicalize | FileCheck %s

// Pure constants with no uses are removed; dyn.add may run user code and stays.
// CHECK-LABEL: func.func @dce
func.func @dce(%a: !dyn.value, %b: !dyn.value) {
  // CHECK-NOT: dyn.undefined
  %u = dyn.undefined
  // CHECK: dyn.add
  %r = dyn.add %a, %b
  return
}
