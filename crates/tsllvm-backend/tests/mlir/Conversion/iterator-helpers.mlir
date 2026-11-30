// RUN: %tsllvm build %e2e/iterators/native_helpers.js --emit=mlir-llvm -o - | FileCheck %s
// CHECK: llvm.call @tsllvm_rt_realm_get
// CHECK: llvm.call @tsllvm_rt_object_get
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK: llvm.call @tsllvm_rt_construct
