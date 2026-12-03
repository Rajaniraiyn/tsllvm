// RUN: %tsllvm build %e2e/objects/named-field-layout.js --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/objects/named-field-layout.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=PLAN

// CHECK-LABEL: llvm.func @tsjs_main(
// CHECK: llvm.call @tsllvm_rt_object_set_literal(
// CHECK-LABEL: llvm.func @tsjs_named_{{[0-9]+}}(
// CHECK: llvm.call @tsllvm_rt_object_get_literal(
// CHECK-LABEL: llvm.func @tsjs_computed_{{[0-9]+}}(
// CHECK: llvm.call @tsllvm_rt_object_get(

// PLAN-LABEL: define internal {{.*}}i64 @tsllvm_rt_object_set_literal(
// PLAN-NOT: @shapes
// PLAN: lshr i64 {{.*}}, 32
// PLAN-NOT: @shapes
// PLAN: and i64 {{.*}}, 255
// PLAN-NOT: @shapes
// PLAN: call {{.*}}@set_literal_miss(
