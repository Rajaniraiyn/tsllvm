// RUN: %tsllvm build %e2e/control/error-stack-trace-limit.js --emit=mlir-llvm -o - | FileCheck %s

// CHECK-LABEL: llvm.func @tsjs_main()
// CHECK: llvm.call @tsllvm_rt_realm_get
// CHECK: llvm.call @tsllvm_rt_object_set
// CHECK: llvm.call @tsllvm_rt_object_delete
