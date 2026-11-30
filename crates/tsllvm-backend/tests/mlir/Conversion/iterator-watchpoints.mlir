// RUN: %tsllvm build %e2e/iterators/prototype-watchpoints.js --emit=mlir-llvm -o - | FileCheck %s
// CHECK-DAG: llvm.call @tsllvm_rt_iterator_open
// CHECK-DAG: llvm.call @tsllvm_rt_iterator_step
// CHECK-DAG: llvm.call @tsllvm_rt_iterator_close
// CHECK-DAG: llvm.call @tsllvm_rt_array_spread
