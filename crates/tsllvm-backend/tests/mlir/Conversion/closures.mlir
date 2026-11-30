// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=inline-argument-loads=false' | FileCheck %s --check-prefix=OUTLINED

// OUTLINED-LABEL: llvm.func @entry(
// OUTLINED: llvm.call @tsllvm_rt_arg(

// CHECK-LABEL: llvm.func @entry(
// CHECK-SAME: %[[SELF:[^:]+]]: i64, %{{[^:]+}}: i64, %[[ARGS:[^:]+]]: !llvm.ptr, %[[COUNT:[^:]+]]: i64
func.func @entry(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %count: i64, %new_target: !dyn.value) -> !dyn.value {
  // CHECK: %[[REF:.*]] = llvm.call @tsllvm_rt_capture_ref(%[[SELF]], %{{.*}}) : (i64, i64) -> !llvm.ptr
  %ref = dyn.capture %self, 0 : !dyn.ref
  // CHECK: %[[SNAPSHOT:.*]] = llvm.call @tsllvm_rt_capture_value(%[[SELF]], %{{.*}}) : (i64, i64) -> i64
  %snapshot = dyn.capture %self, 1 : !dyn.value
  // CHECK: %[[PRESENT:.*]] = llvm.icmp "ult" %{{[^,]+}}, %[[COUNT]]
  // CHECK: llvm.cond_br %[[PRESENT]], ^[[LOAD:bb[0-9]+]], ^[[JOIN:bb[0-9]+]](%{{[^:]+}} : i64)
  // CHECK: ^[[LOAD]]:
  // CHECK: %[[ARG_SLOT:.*]] = llvm.getelementptr %[[ARGS]]
  // CHECK: %[[LOADED:.*]] = llvm.load %[[ARG_SLOT]]
  // CHECK: llvm.br ^[[JOIN]](%[[LOADED]] : i64)
  // CHECK: ^[[JOIN]](%[[ARG:[^:]+]]: i64):
  %arg = dyn.arg %args, %count, 0
  // CHECK: llvm.store %[[ARG]], %[[REF]] : i64, !llvm.ptr
  dyn.store %arg, %ref
  // CHECK: llvm.return %[[SNAPSHOT]] : i64
  return %snapshot : !dyn.value
}

// CHECK-LABEL: llvm.func @run(
// CHECK-SAME: %[[VALUE:[^:]+]]: i64
func.func @run(%value: !dyn.value) -> !dyn.value {
  // CHECK: %[[BUFFER:.*]] = llvm.alloca %{{.*}} x i64
  // CHECK: llvm.br
  cf.br ^call
^call:
  // CHECK: %[[CELL:.*]] = llvm.call @tsllvm_rt_cell(%[[VALUE]])
  %cell = dyn.cell %value
  // CHECK: %[[CODE:.*]] = llvm.mlir.addressof @entry
  // CHECK: %[[CLOSURE:.*]] = llvm.call @tsllvm_rt_closure(%[[CODE]],
  // CHECK: llvm.call @tsllvm_rt_capture_set_ref(%[[CLOSURE]], %{{.*}}, %[[CELL]])
  // CHECK: llvm.call @tsllvm_rt_capture_set_value(%[[CLOSURE]], %{{.*}}, %[[VALUE]])
  %f = dyn.closure @entry, "f", "() => 1", 1, false (%cell, %value) : (!dyn.ref, !dyn.value) -> !dyn.value
  // CHECK: %[[SLOT:.*]] = llvm.getelementptr %[[BUFFER]]
  // CHECK: llvm.store %[[VALUE]], %[[SLOT]]
  // CHECK: llvm.call @tsllvm_rt_call(%[[CLOSURE]], %[[BUFFER]], %{{.*}}) : (i64, !llvm.ptr, i64) -> i64
  %r = dyn.call %f(%value)
  // CHECK: %[[NULL:.*]] = llvm.mlir.zero : !llvm.ptr
  // CHECK: llvm.call @tsllvm_rt_call(%[[CLOSURE]], %[[NULL]], %{{.*}}) : (i64, !llvm.ptr, i64) -> i64
  %missing = dyn.call %f()
  return %r : !dyn.value
}
