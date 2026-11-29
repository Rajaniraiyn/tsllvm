// RUN: tsllvm-opt %s --canonicalize | FileCheck %s

// Pure constants with no uses are removed. dyn.binary may run user code, so it stays.
// CHECK-LABEL: func.func @dce
func.func @dce(%a: !dyn.value, %b: !dyn.value) {
  // CHECK-NOT: dyn.undefined
  %u = dyn.undefined
  // CHECK: dyn.binary "add"
  %r = dyn.binary "add" %a, %b
  return
}
