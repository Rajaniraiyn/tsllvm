// RUN: %tsllvm build %e2e/strings/uri.js --emit=dyn -o - | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/strings/uri.js --emit=llvm-ir -O0 -o "$temp/ir.ll" && FileCheck %s --check-prefix=DECODE < "$temp/ir.ll" && FileCheck %s --check-prefix=ENCODE < "$temp/ir.ll"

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
// ENCODE-LABEL: define {{.*}}@uri_encode(
// ENCODE: call {{.*}}@throw_error_wtf8(i32 {{[^,]+}}, ptr {{.*}}, i64 {{[^)]*}}13)
