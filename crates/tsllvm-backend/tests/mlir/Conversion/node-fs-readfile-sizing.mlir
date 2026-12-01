// RUN: %tsllvm build %e2e/node-fs-readfile-sizing/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm run --runtime-link=bitcode -O0 %e2e/node-fs-readfile-sizing/main.mjs | FileCheck %s --check-prefix=NATIVE

// CHECK: llvm.call @tsllvm_rt_builtin_fs
// NATIVE: 765537 true
// NATIVE-NEXT: 19
// NATIVE-NEXT: 765518 true
// NATIVE-NEXT: 0
