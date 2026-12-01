// RUN: %tsllvm build %e2e/regexp/regexp-matcher-scratch.js -O2 --emit=llvm-ir -o - | FileCheck %s

// CHECK-LABEL: define {{.*}} @tsllvm_rt_regexp_push(
// CHECK: call void @llvm.memcpy
// CHECK: store i64
// CHECK: call void @llvm.memcpy

// CHECK-LABEL: define {{.*}} @tsllvm_rt_regexp_pop(
// CHECK: store i64
// CHECK: call void @llvm.memcpy

// CHECK-LABEL: define {{.*}} @tsllvm_rt_regexp_visit(
// CHECK: call {{.*}} @rx_first_visit(
