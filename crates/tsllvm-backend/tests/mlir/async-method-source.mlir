// RUN: %tsllvm build %e2e/async/async-method-source.js --emit=dyn -o - | FileCheck %s

// CHECK-DAG: dyn.closure {{.*}}"async /* inside */ task() { return 1; }"
// CHECK-DAG: dyn.closure {{.*}}"async /* inside */ * /* before name */ generate() { yield 2; }"
// CHECK-DAG: dyn.closure {{.*}}"* sync() { yield 3; }"
// CHECK-DAG: dyn.closure {{.*}}"get value() { return 4; }"
// CHECK-DAG: dyn.closure {{.*}}"ordinary() {}"
