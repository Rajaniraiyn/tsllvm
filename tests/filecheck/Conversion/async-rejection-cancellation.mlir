// RUN: %tsllvm build %e2e/async/async-rejection-cancellation.js --emit=mlir-llvm -o - | FileCheck %s

// CHECK-DAG: llvm.call @tsllvm_rt_realm_get
// CHECK-DAG: llvm.call @tsllvm_rt_async_drain
