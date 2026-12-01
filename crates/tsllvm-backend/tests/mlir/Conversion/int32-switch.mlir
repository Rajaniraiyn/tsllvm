// RUN: %tsllvm build %e2e/bindings/int32-switch.js --emit=llvm-ir -O0 -o - | FileCheck %s
// RUN: TSLLVM_DISABLE_INT32_SWITCH=1 %tsllvm build %e2e/bindings/int32-switch.js --emit=dyn -o - | FileCheck %s --check-prefix=OFF --implicit-check-not=cf.switch
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && TSLLVM_DISABLE_INT32_SWITCH=1 %tsllvm build %e2e/bindings/int32-switch.js -O2 -o "$temp/program" && node %e2e/bindings/int32-switch.js >"$temp/node" && "$temp/program" >"$temp/native" && diff "$temp/node" "$temp/native"

// CHECK-LABEL: define internal {{.*}} @tsjs_classify_{{[0-9]+}}(
// CHECK: fcmp oeq double
// CHECK: switch i32 {{.*}}, label {{.*}} [
// CHECK-NEXT: i32 -2147483648, label
// CHECK-NEXT: i32 -3, label
// CHECK-NEXT: i32 0, label
// CHECK-NEXT: i32 7, label
// CHECK-NEXT: i32 2147483647, label
// CHECK-NEXT: ]
// CHECK-NOT: switch i32

// OFF: dyn.binary seq
