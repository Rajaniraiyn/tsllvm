// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s

// CHECK-LABEL: llvm.func @json_parse
func.func @json_parse(%source: !dyn.value, %reviver: !dyn.value) -> !dyn.value {
  // CHECK: llvm.mlir.constant(75 : i64)
  // CHECK: llvm.call @tsllvm_rt_intrinsic_call
  %result = dyn.intrinsic.call 75 (%source, %reviver)
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @json_stringify
func.func @json_stringify(%value: !dyn.value, %replacer: !dyn.value, %space: !dyn.value) -> !dyn.value {
  // CHECK: llvm.mlir.constant(76 : i64)
  // CHECK: llvm.call @tsllvm_rt_intrinsic_call
  %result = dyn.intrinsic.call 76 (%value, %replacer, %space)
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @json_stringify_record
func.func @json_stringify_record(%key: !dyn.value, %value: !dyn.value) -> !dyn.value {
  // CHECK: llvm.mlir.constant(79 : i64)
  // CHECK: llvm.call @tsllvm_rt_intrinsic_call
  %result = dyn.intrinsic.call 79 (%key, %value)
  return %result : !dyn.value
}
