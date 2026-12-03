// RUN: %tsllvm build %e2e/node/fs/descriptors/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-COUNT-2: llvm.call @tsllvm_rt_builtin_fs
// CHECK: llvm.call @tsllvm_rt_invoke
