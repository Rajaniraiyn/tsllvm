// RUN: %tsllvm build %e2e/heap/allocator.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=HEAP
// RUN: %tsllvm build %e2e/heap/allocator.js --emit=llvm-ir -O2 -C value-encoding=jsc -o - | FileCheck %s --check-prefix=HEAP
// RUN: %tsllvm build %e2e/console/console_hello.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=SCALAR --implicit-check-not=heap_new_page --implicit-check-not=heap_current

// HEAP-DAG: @heap_current = internal thread_local
// HEAP-DAG: define internal {{.*}}@heap_new_page(
// HEAP-DAG: call {{.*}}@heap_grow(
// SCALAR: define {{.*}}@main(
