// RUN: %tsllvm build %e2e/control/tail-call-stack-frames.mjs --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/control/tail-call-stack-frames.mjs --emit mlir-llvm -o - | FileCheck %s --check-prefix=LLVM

// A strict call in tail position replaces its caller's frame, so it publishes
// no logical stack frame. Other calls in the same function keep theirs.
// DYN-LABEL: func.func @{{.*}}tsjs_countdown_{{[0-9]+}}(
// DYN:       dyn.construct {{.*}} "Error"
// DYN-NEXT:  dyn.stack.leave
// DYN-NOT:   dyn.stack.enter
// DYN:       func.call @{{.*}}tsjs_countdown_{{[0-9]+}}(
// DYN-NOT:   dyn.stack
// DYN:       } loc(

// DYN-LABEL: func.func @{{.*}}tsjs_viaHelper_{{[0-9]+}}(
// DYN:       dyn.stack.enter {{.*}}tail-call-stack-frames.mjs":17:16)
// DYN-NEXT:  func.call @{{.*}}tsjs_pick_{{[0-9]+}}()
// DYN-NEXT:  dyn.stack.leave
// DYN-NOT:   dyn.stack
// DYN:       dyn.invoke {{.*}} "next"
// DYN-NOT:   dyn.stack.leave
// DYN:       dyn.stack.enter {{.*}}tail-call-stack-frames.mjs":18:32)
// DYN-NEXT:  func.call @{{.*}}tsjs_pick_{{[0-9]+}}()
// DYN-NEXT:  dyn.stack.leave
// DYN-NOT:   dyn.stack
// DYN:       dyn.invoke {{.*}} "pick()"
// DYN-NOT:   dyn.stack
// DYN:       } loc(

// DYN-LABEL: func.func @{{.*}}tsjs_tagged_{{[0-9]+}}(
// DYN:       dyn.construct {{.*}} "Error"
// DYN-NEXT:  dyn.stack.leave
// DYN-NOT:   dyn.stack
// DYN:       dyn.invoke {{.*}} "tagged"
// DYN-NOT:   dyn.stack
// DYN:       } loc(

// A call whose result is used afterwards is not a tail call.
// DYN-LABEL: func.func @{{.*}}tsjs_nonTail_{{[0-9]+}}(
// DYN:       dyn.stack.enter {{.*}}tail-call-stack-frames.mjs":32:18)
// DYN-NEXT:  func.call @{{.*}}tsjs_nonTail_{{[0-9]+}}(
// DYN-NEXT:  dyn.stack.leave

// The frame occupies native stack only while its call runs, so it is not
// reserved across the tail call that follows.
// LLVM-LABEL: llvm.func {{.*}}@{{.*}}tsjs_viaHelper_{{[0-9]+}}(
// LLVM:       llvm.call @tsllvm_rt_stack_leave(
// LLVM-NEXT:  llvm.intr.stackrestore
// LLVM:       %[[SP:.+]] = llvm.intr.stacksave : !llvm.ptr
// LLVM-NEXT:  %[[FRAME:.+]] = llvm.alloca %{{.+}} x i64
// LLVM-NEXT:  llvm.call @tsllvm_rt_stack_enter(%[[FRAME]],
// LLVM-NEXT:  llvm.call @{{.*}}tsjs_pick_{{[0-9]+}}()
// LLVM-NEXT:  llvm.call @tsllvm_rt_stack_leave(%[[FRAME]])
// LLVM-NEXT:  llvm.intr.stackrestore %[[SP]]
// LLVM-NOT:   llvm.call @tsllvm_rt_stack_enter(
// LLVM:       llvm.call @tsllvm_rt_invoke_inline(
// LLVM:       llvm.return
