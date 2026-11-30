// RUN: %tsllvm build %e2e/iterators/native_helpers.js --emit=mlir-llvm -o - | FileCheck %s
// CHECK: llvm.call @tsllvm_rt_realm_get
// CHECK: llvm.call @tsllvm_rt_object_get
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK: llvm.call @tsllvm_rt_construct

// RUN: %tsllvm build %e2e/iterators/native_helpers.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=BOOTSTRAP
// BOOTSTRAP-LABEL: llvm.func @tsjs_main
// BOOTSTRAP: llvm.call @tsllvm_rt_install_iterator_helpers

// RUN: %tsllvm build %e2e/console/console_hello.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=PRIMITIVE --implicit-check-not=tsllvm_rt_install_iterator_helpers
// PRIMITIVE-LABEL: llvm.func @tsjs_main
