// RUN: %tsllvm build %e2e/iterators/native_helpers.js --emit=mlir-llvm -o - | FileCheck %s
// CHECK: llvm.call @tsllvm_rt_realm_get
// CHECK: llvm.call @tsllvm_rt_object_get
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK: llvm.call @tsllvm_rt_construct

// RUN: %tsllvm build %e2e/console/console_native.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=PRIMITIVE --implicit-check-not=@iterator_class_from
// RUN: %tsllvm build %e2e/console/console_native.js --emit=llvm-ir -O2 -C keep-builtins=all -o - | FileCheck %s --check-prefix=FULL
// PRIMITIVE-LABEL: define {{.*}}@main(
// FULL: @iterator_class_from
