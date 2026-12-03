// RUN: %tsllvm build %e2e/node/events/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_events
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_module
