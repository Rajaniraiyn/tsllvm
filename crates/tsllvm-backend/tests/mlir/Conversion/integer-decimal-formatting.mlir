// RUN: tsllvm-opt %s --canonicalize --tsllvm-lower-to-llvm | FileCheck %s

// CHECK-DAG: llvm.mlir.global private constant @{{.*}}("4294967295 -4294967295 4294967294.5\0A\00")
// CHECK-LABEL: llvm.func @integer_decimals
// CHECK: llvm.call @tsllvm_rt_console_write
func.func @integer_decimals() {
  %unsignedMax = dyn.number 4294967295.0
  %negative = dyn.number -4294967295.0
  %fraction = dyn.number 4294967294.5
  dyn.print(%unsignedMax, %negative, %fraction)
  return
}
