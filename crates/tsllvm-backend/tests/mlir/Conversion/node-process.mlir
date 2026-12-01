// RUN: %tsllvm build %e2e/node-process/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK: llvm.call @tsllvm_rt_builtin_process
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK: llvm.call @tsllvm_rt_async_install
// CHECK: llvm.call @tsllvm_rt_process_entry
// CHECK: llvm.call @tsllvm_rt_async_drain
