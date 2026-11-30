// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=BOXED

dyn.global @lexical {lexical}
dyn.global @callback_slot {lexical}

func.func private @callback() {
  %ref = dyn.global_ref @callback_slot
  %text = dyn.string "updated"
  dyn.store %text, %ref
  return
}

// CHECK-LABEL: llvm.func @global_alias
// CHECK-NOT: llvm.call @tsllvm_rt_check_init
// CHECK: llvm.fsub
// CHECK-NOT: llvm.call @tsllvm_rt_check_init
// CHECK: llvm.return
// BOXED-LABEL: llvm.func @global_alias
// BOXED: llvm.call @tsllvm_rt_check_init
// BOXED: llvm.call @tsllvm_rt_binary_sub
func.func @global_alias() -> !dyn.value {
  %writer = dyn.global_ref @lexical
  %initial = dyn.number 23.0
  dyn.store %initial, %writer
  %reader = dyn.global_ref @lexical
  %loaded = dyn.load %reader
  %value = dyn.check_init %loaded, "alias"
  %one = dyn.number 1.0
  %result = dyn.binary sub %value, %one
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @after_callback
// CHECK: llvm.call @callback
// CHECK: llvm.call @tsllvm_rt_check_init
// CHECK: llvm.call @tsllvm_rt_binary_add
func.func @after_callback() -> !dyn.value {
  %writer = dyn.global_ref @callback_slot
  %initial = dyn.number 23.0
  dyn.store %initial, %writer
  func.call @callback() : () -> ()
  %reader = dyn.global_ref @callback_slot
  %loaded = dyn.load %reader
  %value = dyn.check_init %loaded, "alias"
  %one = dyn.number 1.0
  %result = dyn.binary add %value, %one
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @private_cell
// CHECK-NOT: llvm.call @tsllvm_rt_check_init
// CHECK: llvm.fsub
// CHECK-NOT: llvm.call @tsllvm_rt_check_init
// CHECK: llvm.return
func.func @private_cell(%cond: i1) -> !dyn.value {
  %initial = dyn.number 23.0
  %cell = dyn.cell %initial
  cf.cond_br %cond, ^write, ^join
^write:
  %other = dyn.number 9.0
  dyn.store %other, %cell
  cf.br ^join
^join:
  %loaded = dyn.load %cell
  %value = dyn.check_init %loaded, "cell"
  %one = dyn.number 1.0
  %result = dyn.binary sub %value, %one
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @capture_alias
// CHECK-NOT: llvm.call @tsllvm_rt_check_init
// CHECK: llvm.fsub
// CHECK: llvm.call @tsllvm_rt_call
// CHECK: llvm.call @tsllvm_rt_check_init
// CHECK: llvm.call @tsllvm_rt_binary_add
func.func @capture_alias(%self: !dyn.value, %update: !dyn.value) -> !dyn.value {
  %cell = dyn.capture %self, 0 : !dyn.ref
  %initial = dyn.number 23.0
  dyn.store %initial, %cell
  %before = dyn.load %cell
  %value = dyn.check_init %before, "capture"
  %one = dyn.number 1.0
  %next = dyn.binary sub %value, %one
  %outcome = dyn.call %update()
  %after = dyn.load %cell
  %checked = dyn.check_init %after, "capture"
  %result = dyn.binary add %checked, %next
  return %result : !dyn.value
}
