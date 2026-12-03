// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=ON
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=private-object-fields=false' | FileCheck %s --check-prefix=OFF
// RUN: %tsllvm build %e2e/objects/private-own-field.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SOURCE

// ON-LABEL: llvm.func @private_field(
// ON-NOT: llvm.call
// ON-NOT: llvm.alloca
// ON: llvm.fadd
// ON-NOT: llvm.call
// ON: llvm.return
// OFF-LABEL: llvm.func @private_field(
// OFF: llvm.call @tsllvm_rt_object_new
// OFF: llvm.call @tsllvm_rt_object_define
// OFF: llvm.call @tsllvm_rt_object_set_literal
func.func @private_field(%value: f64) -> !dyn.value {
  %initial = dyn.box_scalar %value : f64
  %fresh = dyn.object.new
  %key = dyn.string "value"
  %record = dyn.object.define %fresh, %key, %initial, 0
  %checked = dyn.check_init %record, "record"
  %read = dyn.object.get %checked, %key
  %delta = dyn.number 0.5
  %next = dyn.binary add %read, %delta
  %written = dyn.object.set %checked, %key, %next, 1
  %result = dyn.object.get %checked, %key
  return %result : !dyn.value
}

// SOURCE-LABEL: llvm.func @tsjs_total_
// SOURCE-NOT: llvm.call @tsllvm_rt_object_new
// SOURCE-NOT: llvm.call @tsllvm_rt_object_get
// SOURCE: llvm.fmul
// SOURCE-NOT: llvm.call @tsllvm_rt_object_get
// SOURCE-NOT: llvm.call @tsllvm_rt_object_set
// SOURCE-LABEL: llvm.func @tsjs_escaping_
// SOURCE: llvm.call @tsllvm_rt_object_new
// SOURCE: llvm.call @tsllvm_rt_object_get
