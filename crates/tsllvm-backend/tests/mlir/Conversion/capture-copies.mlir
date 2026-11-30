// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=PROVED
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=BOXED
// RUN: %tsllvm build %e2e/bindings/capture-copy-initialization.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SOURCE

// PROVED-LABEL: llvm.func @late_entry(
// PROVED-NOT: @tsllvm_rt_capture_ref
// PROVED: llvm.call @tsllvm_rt_capture_value
// PROVED-NOT: @tsllvm_rt_check_init
// PROVED: llvm.return
// BOXED-LABEL: llvm.func @late_entry(
// BOXED: llvm.call @tsllvm_rt_capture_ref
// BOXED: llvm.call @tsllvm_rt_check_init
func.func @late_entry(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %count: i64, %new_target: !dyn.value) -> !dyn.value {
  %ref = dyn.capture %self, 0 {environment = @late_entry} : !dyn.ref
  %raw = dyn.load %ref
  %checked = dyn.check_init %raw, "binding"
  return %checked : !dyn.value
}

// PROVED-LABEL: llvm.func @early_entry(
// PROVED: llvm.call @tsllvm_rt_capture_ref
// PROVED: llvm.call @tsllvm_rt_check_init
func.func @early_entry(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %count: i64, %new_target: !dyn.value) -> !dyn.value {
  %ref = dyn.capture %self, 0 {environment = @early_entry} : !dyn.ref
  %raw = dyn.load %ref
  %checked = dyn.check_init %raw, "binding"
  return %checked : !dyn.value
}

// PROVED-LABEL: llvm.func @create(
// PROVED: llvm.call @tsllvm_rt_cell
// PROVED: llvm.call @tsllvm_rt_capture_set_ref
// PROVED: llvm.call @tsllvm_rt_capture_set_value
func.func @create(%flag: i1) -> !dyn.value {
  %hole = dyn.hole
  %cell = dyn.cell %hole
  %early = dyn.closure @early_entry, "", "", 0, false (%cell) : (!dyn.ref) -> !dyn.value
  %ignored = dyn.call %early()
  cf.cond_br %flag, ^left, ^right
^left:
  %one = dyn.number 1.0
  cf.br ^init(%one : !dyn.value)
^right:
  %two = dyn.number 2.0
  cf.br ^init(%two : !dyn.value)
^init(%value: !dyn.value):
  dyn.store %value, %cell
  %late = dyn.closure @late_entry, "", "", 0, false (%cell) : (!dyn.ref) -> !dyn.value
  return %late : !dyn.value
}

// SOURCE-LABEL: llvm.func @tsjs_stable_
// SOURCE-NOT: @tsllvm_rt_cell
// SOURCE: llvm.call @tsllvm_rt_capture_set_value
// SOURCE-NOT: @tsllvm_rt_capture_set_ref
// SOURCE: llvm.return
// SOURCE-LABEL: llvm.func @tsjs_parameter_
// SOURCE-NOT: @tsllvm_rt_cell
// SOURCE: llvm.call @tsllvm_rt_capture_set_value
// SOURCE-LABEL: llvm.func @tsjs_mutable_
// SOURCE: llvm.call @tsllvm_rt_cell
// SOURCE: llvm.call @tsllvm_rt_capture_set_ref
