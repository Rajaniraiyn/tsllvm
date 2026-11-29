// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: %tsllvm emit-mlir %e2e/regexp.js | FileCheck %s --check-prefix=FRONTEND

// FRONTEND: dyn.regexp.new @tsjs.regexp.0
// FRONTEND: dyn.regexp.prototype
// FRONTEND-LABEL: func.func private @tsjs.regexp.0
// FRONTEND-DAG: dyn.regexp.character
// FRONTEND-DAG: dyn.regexp.step "push"
// FRONTEND: cf.switch
// FRONTEND: dyn.regexp.step "clear"
// FRONTEND-NOT: regexp.compile

// CHECK-LABEL: llvm.func @make_regexp
func.func @make_regexp() -> !dyn.value {
  // CHECK: llvm.mlir.addressof @match_a
  // CHECK: llvm.call @tsllvm_rt_regexp_new
  %regexp = dyn.regexp.new @match_a, "a", 0, 2, 0, 0, ""
  return %regexp : !dyn.value
}

// CHECK-LABEL: llvm.func @match_a
func.func private @match_a(%state: !llvm.ptr) -> i32 {
  %zero = arith.constant 0 : i64
  // CHECK: llvm.call @tsllvm_rt_regexp_get
  %position = dyn.regexp.step "get" %state, %zero, %zero
  // CHECK: llvm.call @tsllvm_rt_regexp_character
  %matched = dyn.regexp.character %state, "a\00\00\00a\00\00\00", 0
  %result = arith.trunci %matched : i64 to i32
  return %result : i32
}

// CHECK-LABEL: llvm.func @read_prototype
func.func @read_prototype() -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_regexp_prototype()
  %prototype = dyn.regexp.prototype
  return %prototype : !dyn.value
}
