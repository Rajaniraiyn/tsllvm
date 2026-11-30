// RUN: %tsllvm build %e2e/arrays/packed-array-growth.js --emit=llvm-ir -O0 -o - | FileCheck %s

// CHECK-LABEL: define internal {{.*}}void @dense_resize(
// CHECK-DAG: call {{.*}}ptr @realloc(ptr {{(noundef )?}}%{{[^ ,)]+}},
// CHECK-DAG: call {{.*}}void @dense_widen(
// CHECK: ret void
// CHECK-LABEL: define internal {{.*}}void @element_define(
// CHECK: call {{.*}}void @dense_resize(
// CHECK: ret void
