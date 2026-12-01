// RUN: %tsllvm build %e2e/node-fs-promise-files/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK: llvm.call @tsllvm_rt_builtin_fs_promises
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK: llvm.call @tsllvm_rt_async_drain
