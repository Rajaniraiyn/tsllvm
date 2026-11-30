// RUN: %tsllvm build %e2e/modules/builtin-host-exports/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_timers
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_process
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK: llvm.call @tsllvm_rt_async_install
