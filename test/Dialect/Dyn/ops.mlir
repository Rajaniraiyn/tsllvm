// RUN: tsllvm-opt %s | tsllvm-opt | FileCheck %s
// RUN: tsllvm-opt %s --emit-bytecode | tsllvm-opt | FileCheck %s

// CHECK-LABEL: func.func @add
func.func @add() -> !dyn.value {
  // CHECK: %[[U:.*]] = dyn.undefined
  %u = dyn.undefined
  // CHECK: %[[N:.*]] = dyn.number 1.5
  %n = dyn.number 1.5
  // CHECK: dyn.add %[[U]], %[[N]]
  %r = dyn.add %u, %n
  return %r : !dyn.value
}
