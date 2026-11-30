// RUN: %tsllvm build %e2e/test262-host/realms.mjs --test262-host --emit=mlir-llvm -o - | FileCheck %s
//
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK: llvm.call @tsllvm_rt_realm_get
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK: llvm.call @tsllvm_rt_test262_install
//
// RUN: %tsllvm build %e2e/test262-host/constructor-prototypes.mjs --test262-host --emit=dyn -o - | FileCheck %s --check-prefix=CONSTRUCT
//
// CONSTRUCT-LABEL: func.func @mod0.eval
// CONSTRUCT: dyn.realm.get "Reflect"
// CONSTRUCT: dyn.invoke
// CONSTRUCT: dyn.binary instanceof
