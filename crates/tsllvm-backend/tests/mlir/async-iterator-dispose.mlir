// RUN: %tsllvm build %e2e/async/async-iterator-dispose.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=DISPOSE
// RUN: %tsllvm build %e2e/async/async-order.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=PRUNED --implicit-check-not=@async_iterator_dispose

// DISPOSE-LABEL: define internal {{.*}} @async_iterator_dispose(
// DISPOSE: call {{.*}} @tsllvm_rt_object_get(
// DISPOSE: call {{.*}} @tsllvm_rt_await_prepare(
// DISPOSE: call {{.*}} @subscribe_await({{.*}}@async_dispose_delivery
// PRUNED: define{{.*}} @main(
