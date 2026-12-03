// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s

func.func private @callback()

func.func @loop(%runs: i1, %identity: !dyn.value) {
  cf.br ^body
^body:
  %site = dyn.stack.site "loop", loc("example.mjs":8:5)
  %frame = dyn.stack.enter %site as %identity
  func.call @callback() : () -> ()
  dyn.stack.leave %frame
  cf.cond_br %runs, ^body, ^exit
^exit:
  return
}

// The frame is reserved only while its call runs, including in a loop.
// CHECK-LABEL: llvm.func @loop
// CHECK-NOT: llvm.alloca
// CHECK: llvm.br
// CHECK: %[[SITE:[^ ]+]] = llvm.mlir.addressof
// CHECK: %[[SP:[^ ]+]] = llvm.intr.stacksave
// CHECK-NEXT: %[[FRAME:[^ ]+]] = llvm.alloca {{.*}} x i64
// CHECK-NEXT: llvm.call @tsllvm_rt_stack_enter(%[[FRAME]], %[[SITE]], %{{[^)]+}})
// CHECK-NEXT: llvm.call @callback()
// CHECK-NEXT: llvm.call @tsllvm_rt_stack_leave(%[[FRAME]])
// CHECK-NEXT: llvm.intr.stackrestore %[[SP]]
// CHECK-NEXT: llvm.cond_br

func.func @capture(%target: !dyn.value, %skip: !dyn.value) -> !dyn.value {
  %result = dyn.stack.capture %target through %skip
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @capture(
// CHECK-SAME: %[[TARGET:[^:]+]]: i64, %[[SKIP:[^:]+]]: i64)
// CHECK: %[[RESULT:[^ ]+]] = llvm.call @tsllvm_rt_stack_capture(%[[TARGET]], %[[SKIP]])
// CHECK-NEXT: llvm.return %[[RESULT]] : i64
