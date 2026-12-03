// RUN: %tsllvm build %e2e/async/async-method-names.js --emit=mlir-llvm -O0 -o - | FileCheck %s

// CHECK: llvm.call @tsllvm_rt_async_function(
// CHECK: llvm.call @tsllvm_rt_class_method(
// CHECK: llvm.call @tsllvm_rt_async_generator_function(
// CHECK: llvm.call @tsllvm_rt_class_method(
// CHECK-DAG: llvm.call @tsllvm_rt_function_set_name(
