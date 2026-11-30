// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: %tsllvm build %e2e/objects/objects-errors.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=BUILTIN
// BUILTIN-DAG: llvm.call @tsllvm_rt_object_get({{.*}}) : (i64, i64, !llvm.ptr) -> i64
// BUILTIN-DAG: llvm.call @tsllvm_rt_take_exception() : () -> i64

// CHECK-LABEL: llvm.func @raise(
// CHECK-SAME: %[[VALUE:.*]]: i64) -> i64
func.func @raise(%v: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_raise(%[[VALUE]])
  dyn.raise %v
  // CHECK: %[[TOKEN:.*]] = llvm.mlir.constant(-1688849860263931 : i64)
  // CHECK: llvm.return %[[TOKEN]] : i64
  dyn.return_exception
}

// CHECK-LABEL: llvm.func @handle(
func.func @handle(%x: !dyn.value, %y: !dyn.value) -> !dyn.value {
  // CHECK: %[[CHECKED:.*]] = llvm.call @tsllvm_rt_check_init
  %checked = dyn.check_init %x, "x"
  // CHECK: %[[FAILED:.*]] = llvm.icmp "eq" %[[CHECKED]],
  %failed = dyn.is_exception %checked
  // CHECK: llvm.cond_br %[[FAILED]], ^[[HANDLE:bb[0-9]+]], ^[[CALL:bb[0-9]+]]
  cf.cond_br %failed, ^catch, ^call
^call:
  // CHECK: ^[[CALL]]:
  // CHECK: %[[RESULT:.*]] = llvm.call @raise
  %result = func.call @raise(%y) : (!dyn.value) -> !dyn.value
  // CHECK: %[[THREW:.*]] = llvm.icmp "eq" %[[RESULT]],
  %threw = dyn.is_exception %result
  // CHECK: llvm.cond_br %[[THREW]], ^[[HANDLE]], ^{{.*}}(%[[RESULT]] : i64)
  cf.cond_br %threw, ^catch, ^finally(%result : !dyn.value)
^catch:
  // CHECK: ^[[HANDLE]]:
  // CHECK: %[[PAYLOAD:.*]] = llvm.call @tsllvm_rt_take_exception()
  %payload = dyn.take_exception
  // CHECK: llvm.br ^{{.*}}(%[[PAYLOAD]] : i64)
  cf.br ^finally(%payload : !dyn.value)
^finally(%saved: !dyn.value):
  // CHECK: llvm.call @tsllvm_rt_console_write(
  dyn.print()
  // CHECK: llvm.return
  return %saved : !dyn.value
}

// CHECK-LABEL: llvm.func @check_global(
// CHECK: llvm.call @tsllvm_rt_check_init
func.func @check_global(%value: !dyn.value) -> !dyn.value {
  %checked = dyn.check_init %value, "x" {message = "x is not defined"}
  return %checked : !dyn.value
}
