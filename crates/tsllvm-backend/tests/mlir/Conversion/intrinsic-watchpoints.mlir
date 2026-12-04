// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm="force-intrinsic-miss=true" | FileCheck %s --check-prefix=MISS --implicit-check-not=tsllvm_rt_intrinsic_pristine
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm="cold-path-weights=false" | FileCheck %s --check-prefix=WEIGHTS-OFF --implicit-check-not='weights('
// WEIGHTS-OFF: llvm.cond_br
// MISS-LABEL: llvm.func @guarded
// MISS: llvm.mlir.constant(false)
// MISS: llvm.call @tsllvm_rt_realm_get

// CHECK-LABEL: llvm.func @guarded
func.func @guarded(%arg: !dyn.value) {
  // CHECK: llvm.call @tsllvm_rt_intrinsic_pristine
  // CHECK: llvm.cond_br {{.*}}weights({{.*}}2000, 1
  %pristine = dyn.intrinsic.pristine 0
  cf.cond_br %pristine, ^fast, ^generic

^fast:
  // CHECK: llvm.call @tsllvm_rt_console_one
  dyn.print(%arg)
  return

^generic:
  // CHECK: llvm.call @tsllvm_rt_realm_get
  // CHECK: llvm.call @tsllvm_rt_object_get
  // CHECK: llvm.call @tsllvm_rt_invoke
  %console = dyn.realm.get "console", 0
  %key = dyn.string "log"
  %callee = dyn.object.get %console, %key
  %unused = dyn.invoke %callee, %console(%arg) "console.log"
  return
}

// CHECK-LABEL: llvm.func @realm
func.func @realm() -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_realm_global
  %global = dyn.realm.global
  return %global : !dyn.value
}

// CHECK-LABEL: llvm.func @sloppy_receiver
func.func @sloppy_receiver(%receiver: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_sloppy_receiver
  %value = dyn.realm.sloppy_receiver %receiver
  return %value : !dyn.value
}

// CHECK-LABEL: llvm.func @constructor
func.func @constructor(%arg: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_builtin_Boolean
  %value = dyn.intrinsic.call 13 (%arg)
  return %value : !dyn.value
}

// CHECK-LABEL: llvm.func @numbers
func.func @numbers(%lhs: !dyn.value, %rhs: !dyn.value) -> !dyn.value {
  %valid = dyn.number_pair %lhs, %rhs
  // CHECK: llvm.cond_br {{.*}}weights({{.*}}2000, 1
  cf.cond_br %valid, ^fast, ^generic
^fast:
  %result = dyn.number_sub %lhs, %rhs
  return %result : !dyn.value
^generic:
  %result2 = dyn.binary sub %lhs, %rhs
  return %result2 : !dyn.value
}
