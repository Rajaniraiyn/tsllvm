// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm='guard-array-methods=false' | FileCheck %s --check-prefix=GENERIC

// CHECK-NOT: @tsllvm_rt_array_method
// CHECK-NOT: @tsllvm_rt_array_invoke
// CHECK-LABEL: llvm.func @tsjs_main(
func.func @tsjs_main() {
  %array = dyn.array.new
  %key = dyn.string "push"
  %element = dyn.number 42.0
  // GENERIC: llvm.call @tsllvm_rt_object_get
  %method = dyn.array.method %array, %key, 0
  // CHECK: llvm.call @tsllvm_rt_array_direct
  // GENERIC: llvm.call @tsllvm_rt_invoke
  %result = dyn.array.invoke %method, %array(%element) "push", 0
  dyn.print(%result)
  return
}
