// RUN: %tsllvm build %e2e/async/async-park-shared-queue.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=PARK
// RUN: %tsllvm build %e2e/async/async-order.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=FUNCTION

// PARK-DAG: llvm.call @tsllvm_rt_async_park_at(
// PARK-DAG: llvm.call @tsllvm_rt_async_generator_park(
// FUNCTION-NOT: @run_async_generator
// FUNCTION-NOT: @async_generator_delivery
// FUNCTION: define{{.*}} @main(
// FUNCTION-NOT: @run_async_generator
// FUNCTION-NOT: @async_generator_delivery
