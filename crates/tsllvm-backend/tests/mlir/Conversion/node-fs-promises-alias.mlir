// RUN: %tsllvm build %e2e/node-fs-promises-alias/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_module
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK-NOT: llvm.call @tsllvm_rt_async_install
// CHECK: llvm.return
