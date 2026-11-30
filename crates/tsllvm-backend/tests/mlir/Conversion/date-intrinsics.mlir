// RUN: %tsllvm build %e2e/date/date_utc.js --emit=mlir-llvm -o - | FileCheck %s

// CHECK-LABEL: llvm.func @tsjs_main
// CHECK: llvm.call @tsllvm_rt_realm_get
// CHECK: llvm.call @tsllvm_rt_construct
// CHECK: llvm.call @tsllvm_rt_intrinsic_pristine
// CHECK: llvm.call @tsllvm_rt_intrinsic_call
// CHECK: llvm.call @tsllvm_rt_invoke

// RUN: %tsllvm build %e2e/date/date_static.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=PRISTINE
// PRISTINE-LABEL: llvm.func @tsjs_main
// PRISTINE-NOT: llvm.call @tsllvm_rt_intrinsic_pristine
// PRISTINE: llvm.call @tsllvm_rt_intrinsic_call
// PRISTINE-NOT: llvm.call @tsllvm_rt_intrinsic_pristine
