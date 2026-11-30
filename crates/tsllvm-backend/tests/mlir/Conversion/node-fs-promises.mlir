// RUN: %tsllvm build %e2e/node-fs-promises/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK: llvm.call @tsllvm_rt_builtin_fs_promises
// CHECK: llvm.call @tsllvm_rt_async_drain
