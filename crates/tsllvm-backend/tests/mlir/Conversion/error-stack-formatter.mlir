// RUN: %tsllvm build %e2e/control/error-prepare-stack-trace.js --emit=mlir-llvm -o - | FileCheck %s

// CHECK-LABEL: llvm.func @tsjs_main()
// CHECK: llvm.call @tsllvm_rt_realm_get
// CHECK: llvm.call @tsllvm_rt_object_get
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK: llvm.call @tsllvm_rt_construct
// CHECK: llvm.call @tsllvm_rt_object_set
