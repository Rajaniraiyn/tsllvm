// RUN: tsllvm-opt %s --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=PROVED
// RUN: tsllvm-opt %s --mem2reg '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=DISABLED
// RUN: %tsllvm build %e2e/bindings/slot-facts.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// PROVED-LABEL: llvm.func @merge(
// PROVED-NOT: llvm.call @tsllvm_rt_check_init
// PROVED-NOT: llvm.icmp
// PROVED: llvm.fsub
// PROVED-NOT: llvm.fcmp
// PROVED-NOT: llvm.call @tsllvm_rt_binary_sub
// PROVED: llvm.return
// DISABLED-LABEL: llvm.func @merge(
// DISABLED: llvm.call @tsllvm_rt_check_init
// DISABLED: llvm.call @tsllvm_rt_binary_sub
func.func @merge(%cond: i1) -> !dyn.value {
  %slot = dyn.local
  %hole = dyn.hole
  dyn.store %hole, %slot
  cf.cond_br %cond, ^left, ^right
^left:
  %a = dyn.number 3.0
  dyn.store %a, %slot
  cf.br ^join
^right:
  %b = dyn.number 4.0
  dyn.store %b, %slot
  cf.br ^join
^join:
  %raw = dyn.load %slot
  %value = dyn.check_init %raw, "counter"
  %failed = dyn.is_exception %value
  cf.cond_br %failed, ^error, ^subtract
^error:
  dyn.return_exception
^subtract:
  %one = dyn.number 1.0
  %result = dyn.binary sub %value, %one
  return %result : !dyn.value
}

// PROVED-LABEL: llvm.func @maybe_tdz(
// PROVED: llvm.call @tsllvm_rt_check_init
// PROVED: llvm.icmp "eq"
func.func @maybe_tdz(%cond: i1) -> !dyn.value {
  %slot = dyn.local
  %hole = dyn.hole
  dyn.store %hole, %slot
  cf.cond_br %cond, ^write, ^join
^write:
  %number = dyn.number 7.0
  dyn.store %number, %slot
  cf.br ^join
^join:
  %value = dyn.load %slot
  %checked = dyn.check_init %value, "value"
  %failed = dyn.is_exception %checked
  cf.cond_br %failed, ^error, ^return
^error:
  dyn.return_exception
^return:
  return %checked : !dyn.value
}

// NATIVE-LABEL: llvm.func @tsjs_countdown_
// NATIVE-NOT: tsllvm_rt_check_init
// NATIVE: llvm.fsub
// NATIVE-NOT: tsllvm_rt_check_init
// NATIVE-LABEL: llvm.func @tsjs_copyCapture_
// NATIVE-NOT: tsllvm_rt_check_init
// NATIVE: llvm.call @tsllvm_rt_capture_set_value
// NATIVE-LABEL: llvm.func @tsjs_assignConst_
// NATIVE-NOT: tsllvm_rt_check_init
// NATIVE: llvm.call @tsllvm_rt_throw_error
// NATIVE-LABEL: llvm.func @tsjs_earlyGlobalRead_
// NATIVE: llvm.call @tsllvm_rt_check_init
// NATIVE-LABEL: llvm.func @tsjs_iteration_
// NATIVE: llvm.call @tsllvm_rt_cell
// NATIVE: llvm.call @tsllvm_rt_check_init
// NATIVE: llvm.call @tsllvm_rt_capture_set_ref

// PROVED-LABEL: llvm.func @partial_proof(
// PROVED: llvm.icmp
// PROVED-NOT: llvm.icmp
// PROVED-NOT: llvm.and
// PROVED: llvm.cond_br
// PROVED: llvm.fsub
// PROVED: llvm.call @tsllvm_rt_binary_sub
func.func @partial_proof(%right: !dyn.value) -> !dyn.value {
  %left = dyn.number 9.0
  %numbers = dyn.number_pair %left, %right
  cf.cond_br %numbers, ^fast, ^slow
^fast:
  %result = dyn.number_sub %left, %right
  return %result : !dyn.value
^slow:
  %fallback = dyn.binary sub %left, %right
  return %fallback : !dyn.value
}
