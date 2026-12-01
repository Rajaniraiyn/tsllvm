// RUN: %tsllvm build %e2e/../../bench/error-throw-unobserved-stack.js --emit=llvm-ir -O2 -o - | FileCheck %s --implicit-check-not=tsllvm_rt_stack_enter --implicit-check-not=tsllvm_rt_stack_capture --implicit-check-not=tsllvm_rt_stack_format

// CHECK: define{{.*}} @main(
