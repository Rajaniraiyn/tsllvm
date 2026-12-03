// RUN: %tsllvm build %e2e/../../bench/error-throw-unobserved-stack.js --emit=llvm-ir -O2 -o - | FileCheck %s --implicit-check-not=tsllvm_rt_stack_capture --implicit-check-not=stack_snapshot_get --implicit-check-not=error_capture_stack_trace
// CHECK: define {{.*}} @main(
