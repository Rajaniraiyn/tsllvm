// RUN: %tsllvm emit-mlir %e2e/regexp/regexp-search-start.js | FileCheck %s

// CHECK-LABEL: func.func private @tsjs.regexp.0(
// CHECK: [[START:%.*]] = arith.constant 0 : i64
// CHECK: [[START_ONLY:%.*]] = arith.constant 16 : i64
// CHECK-NEXT: {{.*}} = dyn.regexp.step "assert" {{.*}}, [[START]], [[START_ONLY]]

// CHECK-LABEL: func.func private @tsjs.regexp.1(
// CHECK: [[ALTERNATIVE_START:%.*]] = arith.constant 0 : i64
// CHECK: {{.*}} = dyn.regexp.step "assert" {{.*}}, [[ALTERNATIVE_START]], [[ALTERNATIVE_START]]

// CHECK-LABEL: func.func private @tsjs.regexp.2(
// CHECK: [[LINE_START:%.*]] = arith.constant 0 : i64
// CHECK: [[MULTILINE:%.*]] = arith.constant 8 : i64
// CHECK-NEXT: {{.*}} = dyn.regexp.step "assert" {{.*}}, [[LINE_START]], [[MULTILINE]]
