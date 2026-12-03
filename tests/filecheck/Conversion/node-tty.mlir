// RUN: %tsllvm build %e2e/modules/tty/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK: llvm.call @tsllvm_rt_builtin_tty
