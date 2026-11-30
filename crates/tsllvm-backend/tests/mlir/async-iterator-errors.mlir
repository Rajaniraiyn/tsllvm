// RUN: %tsllvm build %e2e/async/async-iterator-errors.js --emit=mlir-llvm -o - | FileCheck %s

// CHECK-DAG: llvm.call @tsllvm_rt_async_generator_create(
// CHECK-DAG: llvm.call @tsllvm_rt_async_iterator_open(
// CHECK-DAG: llvm.call @tsllvm_rt_async_delegate(
