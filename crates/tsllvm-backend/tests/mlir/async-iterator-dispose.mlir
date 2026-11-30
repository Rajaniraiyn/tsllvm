// RUN: %tsllvm build %e2e/async/async-iterator-dispose.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=DISPOSE
// RUN: %tsllvm build %e2e/async/async-order.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=PRUNED --implicit-check-not=@async_iterator_dispose

// DISPOSE-LABEL: define internal {{.*}} @async_iterator_dispose(
// DISPOSE: @async_dispose_delivery
// PRUNED: define{{.*}} @main(
