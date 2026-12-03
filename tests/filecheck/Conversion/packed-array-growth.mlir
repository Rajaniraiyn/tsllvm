// RUN: ir=$(%tsllvm build %e2e/arrays/packed-array-growth.js --emit=llvm-ir -O0 -o -) && FileCheck %s --check-prefix=ELEMENT <<< "$ir" && FileCheck %s --check-prefix=RESIZE <<< "$ir"

// ELEMENT-LABEL: define internal {{.*}}void @element_define(
// ELEMENT: call void @llvm.memset.{{[^ (]+}}(ptr {{[^,]+}}, i8 -1,
// ELEMENT: call void @llvm.memset.{{[^ (]+}}(ptr {{[^,]+}}, i8 0,
// ELEMENT-LABEL: {{^}}}

// RESIZE-LABEL: define internal {{.*}}void @dense_resize(
// RESIZE-DAG: call {{.*}}ptr @realloc(ptr {{(noundef )?}}%{{[^ ,)]+}},
// RESIZE-DAG: call {{.*}}void @dense_widen(
// RESIZE: ret void
// RESIZE-LABEL: {{^}}}
