// RUN: %tsllvm build %e2e/arrays/dense-index-access.js --emit=llvm-ir -O0 -o - | FileCheck %s

// An existing element is replaced in place. A missing one is added directly
// once Array.prototype and Object.prototype are known to have no indices.
// Neither path converts the int32 key to a double.
// CHECK-LABEL: define internal {{.*}}i64 @tsllvm_rt_object_set_i32_key(
// CHECK-NOT: fptoui
// CHECK-NOT: {{^}}}
// CHECK: call {{.*}}@dense_resize(
// CHECK-NOT: {{^}}}
// CHECK: call {{.*}}@arm_array_prototypes_index_free(
// CHECK-NOT: fptoui
// CHECK-NOT: {{^}}}
// CHECK: call {{.*}}@element_define(ptr {{.*}}, ptr {{.*}}null, i32 {{.*}}%1,
// CHECK-NOT: fptoui
// CHECK: ret i64
