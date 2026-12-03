// RUN: %tsllvm build %e2e/node/url/default/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_url
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_module
