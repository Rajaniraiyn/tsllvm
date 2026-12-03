// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s

func.func private @callback()

func.func @loop(%runs: i1) {
  cf.br ^body
^body:
  %site = dyn.stack.site "loop", loc("example.mjs":8:5)
  %frame = dyn.stack.enter %site
  func.call @callback() : () -> ()
  dyn.stack.leave %frame
  cf.cond_br %runs, ^body, ^exit
^exit:
  return
}

// CHECK-LABEL: llvm.func @loop
// CHECK: %[[FRAME:[^ ]+]] = llvm.alloca {{.*}} x !llvm.ptr
// CHECK: llvm.br
// CHECK: %[[SITE:[^ ]+]] = llvm.mlir.addressof
// CHECK: llvm.call @tsllvm_rt_stack_enter(%[[FRAME]], %[[SITE]])
// CHECK-NEXT: llvm.call @callback()
// CHECK-NEXT: llvm.call @tsllvm_rt_stack_leave(%[[FRAME]])
// CHECK-NEXT: llvm.cond_br
