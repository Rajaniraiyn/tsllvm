// RUN: %tsllvm build %e2e/objects/registry_prototype_properties.js --emit=mlir-llvm -o - | FileCheck %s
// CHECK-DAG: llvm.call @tsllvm_rt_realm_get
// CHECK-DAG: llvm.call @tsllvm_rt_object_get
// CHECK-DAG: llvm.call @tsllvm_rt_object_set
// CHECK-DAG: llvm.call @tsllvm_rt_array_spread
// RUN: %tsllvm emit-mlir %e2e/objects/core_constructor_watchpoints.js | FileCheck %s --check-prefix=CTORS
// CTORS-DAG: dyn.invoke {{.*}} "Number"
// CTORS-DAG: dyn.construct {{.*}} "Number"
