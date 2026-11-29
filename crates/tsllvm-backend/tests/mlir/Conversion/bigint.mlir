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
  // CHECK: llvm.call @tsllvm_rt_binary_shr(%[[SUM]], %[[INC]])
  %r = dyn.binary shr %sum, %inc
  return %r : !dyn.value
}

// CHECK-LABEL: llvm.func @globals
func.func @globals() -> !dyn.value {
  // CHECK: %[[CTOR:.*]] = llvm.call @tsllvm_rt_bigint_constructor
  %constructor = dyn.bigint.constructor
  // CHECK: llvm.call @tsllvm_rt_json_object
  %json = dyn.json.object
  // CHECK: llvm.call @tsllvm_rt_invoke(%[[CTOR]],
  %result = dyn.invoke %constructor, %json() "BigInt"
  return %result : !dyn.value
}
