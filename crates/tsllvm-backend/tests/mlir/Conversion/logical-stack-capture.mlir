// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s

func.func @capture(%target: !dyn.value, %skip: !dyn.value) -> !dyn.value {
  %site = dyn.stack.site "capture", loc("example.mjs":2:9)
  %frame = dyn.stack.enter %site
  %result = dyn.stack.capture %target through %skip
  dyn.stack.leave %frame
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @capture(%[[TARGET:[^:]+]]: i64, %[[SKIP:[^:]+]]: i64)
// CHECK: llvm.call @tsllvm_rt_stack_enter
// CHECK-NEXT: %[[RESULT:[^ ]+]] = llvm.call @tsllvm_rt_stack_capture(%[[TARGET]], %[[SKIP]]) : (i64, i64) -> i64
// CHECK-NEXT: llvm.call @tsllvm_rt_stack_leave
// CHECK-NEXT: llvm.return %[[RESULT]] : i64
