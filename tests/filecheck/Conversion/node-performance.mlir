// RUN: %tsllvm build %e2e/modules/performance/main.mjs --emit mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/console/console_hello.js --emit llvm-ir -O2 -o - | FileCheck %s --check-prefix=UNUSED --implicit-check-not=@clock_gettime

// CHECK: llvm.call @tsllvm_rt_builtin_perf_hooks
// UNUSED: define {{.*}}@main(
