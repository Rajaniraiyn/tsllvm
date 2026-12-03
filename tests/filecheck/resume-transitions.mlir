// RUN: %tsllvm build %e2e/async/resume-transitions.js --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm emit-mlir %e2e/async/resume-transitions.js | tsllvm-opt --tsllvm-split-suspensions | FileCheck %s --check-prefix=SPLIT --implicit-check-not=dyn.generator.start --implicit-check-not=dyn.async.start --implicit-check-not=dyn.async_generator.start
// RUN: tsllvm-opt %s --tsllvm-split-suspensions --verify-diagnostics
// CHECK-DAG: llvm.call @tsllvm_rt_frame_create
// CHECK-DAG: llvm.call @tsllvm_rt_frame_suspend
// CHECK-DAG: llvm.call @tsllvm_rt_async_frame
// CHECK-DAG: llvm.call @tsllvm_rt_async_park
// CHECK-DAG: llvm.call @tsllvm_rt_async_generator_create
// CHECK-DAG: llvm.call @tsllvm_rt_async_generator_park
// SPLIT-DAG: dyn.frame.create
// SPLIT-DAG: dyn.async.frame
// SPLIT-DAG: dyn.async_generator.create
// SPLIT-DAG: func.func @tsjs_plainResult_

func.func @orphan(%value: !dyn.value) -> !dyn.value {
  // expected-error @+1 {{expected an owning suspendable activation}}
  dyn.suspend %value, 0, ^resume
^resume(%kind: i64, %result: !dyn.value):
  return %result : !dyn.value
}
