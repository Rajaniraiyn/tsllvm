// RUN: { echo 'module attributes {dyn.use_jsc_encoding = true} {'; cat %s; echo '}'; } | tsllvm-opt --tsllvm-lower-to-llvm | FileCheck %s --check-prefixes=CHECK,JSC
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefixes=CHECK,NANBOX

// CHECK-LABEL: llvm.func @operands
func.func @operands(%object: !dyn.value) -> !dyn.value {
  // NANBOX: %[[ONE:.*]] = llvm.mlir.constant(-1970324836974591 : i64)
  // JSC: %[[ONE:.*]] = llvm.mlir.constant(281474976710657 : i64)
  %one = dyn.bigint "1"
  // CHECK: %[[WIDE:.*]] = llvm.call @tsllvm_rt_bigint_lit
  %wide = dyn.bigint "18446744073709551617"
  // CHECK: %[[SUM:.*]] = llvm.call @tsllvm_rt_binary_add(%[[ONE]], %[[WIDE]])
  %sum = dyn.binary add %one, %wide
  // CHECK: %[[NUMERIC:.*]] = llvm.call @tsllvm_rt_unary_tonumeric
  %numeric = dyn.unary tonumeric %object
  // CHECK: %[[INC:.*]] = llvm.call @tsllvm_rt_unary_inc(%[[NUMERIC]])
  %inc = dyn.unary inc %numeric
  // CHECK: llvm.call @tsllvm_rt_binary_shr_wide(%[[SUM]], %[[INC]])
  %r = dyn.binary shr %sum, %inc
  return %r : !dyn.value
}

// RUN: %tsllvm build %e2e/bigint/bigint-realm.js --emit=dyn -o - | FileCheck %s --check-prefix=REGISTERED
// RUN: %tsllvm build %e2e/bigint/bigint-realm.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=REALM
// RUN: %tsllvm build %e2e/bigint/bigint-realm.js --emit=mlir-llvm -o - --pipeline="builtin.module(tsllvm-lower-to-llvm{force-intrinsic-miss=true})" | FileCheck %s --check-prefix=MISS --implicit-check-not=tsllvm_rt_intrinsic_pristine

// REGISTERED-LABEL: func.func @tsjs_main
// REGISTERED: dyn.intrinsic.pristine 17
// REGISTERED: dyn.realm.get "BigInt", 0
// REGISTERED: dyn.intrinsic.call 17 (
// REGISTERED: dyn.invoke {{.*}} "BigInt"

// REALM-LABEL: llvm.func @tsjs_main
// REALM: llvm.call @tsllvm_rt_realm_get
// REALM: llvm.call @tsllvm_rt_intrinsic_pristine
// REALM: llvm.cond_br
// REALM: llvm.call @tsllvm_rt_builtin_BigInt
// REALM: llvm.call @tsllvm_rt_invoke
// MISS-LABEL: llvm.func @tsjs_main
// MISS: llvm.call @tsllvm_rt_realm_get
// MISS: llvm.call @tsllvm_rt_invoke

// RUN: %tsllvm emit-mlir %e2e/bigint/bigint-iteration.js | FileCheck %s --check-prefix=ITERATION
// ITERATION-DAG: dyn.bigint
// ITERATION-DAG: dyn.unary tonumeric
// ITERATION-DAG: dyn.iterator.open
// ITERATION-DAG: dyn.invoke_spread {{.*}} "BigInt.asUintN"

// RUN: %tsllvm build %e2e/bigint/bigint-errors.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=CAUGHT
// CAUGHT-DAG: llvm.call @tsllvm_rt_invoke
// CAUGHT-DAG: llvm.call @tsllvm_rt_take_exception() : () -> i64
