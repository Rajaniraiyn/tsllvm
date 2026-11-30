// RUN: %tsllvm build %e2e/objects/object-descriptors.js --script --emit=mlir-llvm -o - | FileCheck %s

// The fixture warms a load site and reads through it again after changing
// property kind and integrity. Lower the reads through the runtime IC.
// CHECK-DAG: llvm.mlir.addressof @tsjs.cache.
// CHECK-DAG: llvm.call @tsllvm_rt_object_get
// CHECK-DAG: llvm.call @tsllvm_rt_object_define
// CHECK-DAG: llvm.call @tsllvm_rt_object_set
// CHECK-DAG: llvm.call @tsllvm_rt_class_field
// CHECK-DAG: llvm.call @tsllvm_rt_invoke
