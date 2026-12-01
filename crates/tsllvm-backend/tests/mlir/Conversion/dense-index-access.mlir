// RUN: %tsllvm build %e2e/arrays/dense-index-access.js --emit=llvm-ir -O0 -o - | FileCheck %s

// CHECK-LABEL: define internal {{.*}}i64 @tsllvm_rt_object_set_i32_key(
// CHECK-NOT: fptoui
// CHECK-NOT: call {{.*}}@element_define(
// CHECK-NOT: {{^}}}
// CHECK: call {{.*}}@dense_resize(
// CHECK-NOT: fptoui
// CHECK-NOT: call {{.*}}@element_define(
// CHECK: ret i64
