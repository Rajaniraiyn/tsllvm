// RUN: %tsllvm build %e2e/strings/uri.js --emit=dyn -o - | FileCheck %s
// RUN: ir=$(%tsllvm build %e2e/strings/uri.js --emit=llvm-ir -O0 -o -) && FileCheck %s --check-prefix=DECODE <<< "$ir" && FileCheck %s --check-prefix=ENCODE <<< "$ir"

// CHECK: dyn.realm.get "encodeURI", 0
// CHECK: dyn.invoke {{.*}} "encodeURI"
// CHECK: dyn.realm.get "encodeURIComponent", 0
// CHECK: dyn.invoke {{.*}} "encodeURIComponent"
// CHECK: dyn.realm.get "decodeURI", 0
// CHECK: dyn.invoke {{.*}} "decodeURI"
// CHECK: dyn.realm.get "decodeURIComponent", 0
// CHECK: dyn.invoke {{.*}} "decodeURIComponent"

// DECODE-LABEL: define {{.*}}@uri_decode(
// DECODE: call {{.*}}@throw_error_wtf8(i32 {{[^,]+}}, ptr {{.*}}, i64 {{[^)]*}}13)
// DECODE-LABEL: {{^}}}
// ENCODE-LABEL: define {{.*}}@uri_encode(
// ENCODE: call {{.*}}@throw_error_wtf8(i32 {{[^,]+}}, ptr {{.*}}, i64 {{[^)]*}}13)
// ENCODE-LABEL: {{^}}}
