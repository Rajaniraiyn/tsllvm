// RUN: %tsllvm build %e2e/async/resume-transitions.js --emit=mlir-llvm -o - | FileCheck %s
// CHECK-DAG: llvm.call @tsllvm_rt_frame_create
// CHECK-DAG: llvm.call @tsllvm_rt_frame_suspend
// CHECK-DAG: llvm.call @tsllvm_rt_async_frame
// CHECK-DAG: llvm.call @tsllvm_rt_async_park
// CHECK-DAG: llvm.call @tsllvm_rt_async_generator_create
// CHECK-DAG: llvm.call @tsllvm_rt_async_generator_park
