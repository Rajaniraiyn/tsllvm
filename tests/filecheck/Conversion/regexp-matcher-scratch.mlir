// RUN: %tsllvm build %e2e/regexp/regexp-matcher-scratch.js -O2 --emit=llvm-ir -o - | FileCheck %s

// A choice is three words; registers are restored from the trail, not
// copied. Growing either stack is out of line.
// CHECK-LABEL: define {{.*}} @tsllvm_rt_regexp_push(
// CHECK-NOT: @llvm.memcpy
// CHECK-NOT: {{^}}}
// CHECK: store i64
// CHECK-NOT: @llvm.memcpy
// CHECK: {{^}}}

// CHECK-LABEL: define {{.*}} @tsllvm_rt_regexp_pop(
// CHECK-NOT: @llvm.memcpy
// CHECK: store i64
// CHECK-NOT: @llvm.memcpy
// CHECK: {{^}}}

// CHECK-LABEL: define {{.*}} @tsllvm_rt_regexp_visit(
// CHECK: call {{.*}} @rx_first_visit(
