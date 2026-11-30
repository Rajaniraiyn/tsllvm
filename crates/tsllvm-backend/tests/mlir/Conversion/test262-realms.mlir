// RUN: %tsllvm build %e2e/test262-host/realms.mjs --test262-host --emit=mlir-llvm -o - | FileCheck %s
//
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK: llvm.call @tsllvm_rt_realm_get
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK: llvm.call @tsllvm_rt_test262_install
