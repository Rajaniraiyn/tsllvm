// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: %tsllvm emit-mlir %e2e/regexp/regexp.js | FileCheck %s --check-prefix=FRONTEND

// FRONTEND: dyn.regexp.new @tsjs.regexp.0
// FRONTEND: dyn.realm.get "RegExp"
// FRONTEND-LABEL: func.func private @tsjs.regexp.0
// FRONTEND-DAG: dyn.regexp.character
// FRONTEND-DAG: dyn.regexp.step "push"
// FRONTEND: cf.switch
// FRONTEND: dyn.regexp.step "clear"
// FRONTEND-NOT: regexp.compile

// Only "a" can start a match: bit 97 of the unit bitmap.
// CHECK: llvm.mlir.global private constant @[[GLOBAL:tsjs.str.[0-9]+]]("\00\00\00\00\00\00\00\00\00\00\00\00\02\00
// CHECK-LABEL: llvm.func @make_regexp
func.func @make_regexp() -> !dyn.value {
  // CHECK: llvm.mlir.addressof @match_a
  // CHECK: [[NONE:%[0-9]+]] = llvm.mlir.zero
  // CHECK: llvm.call @tsllvm_rt_regexp_new({{.*}}, [[NONE]])
  %regexp = dyn.regexp.new @match_a, "a", 0, 2, 0, 0, "", ""
  return %regexp : !dyn.value
}

// CHECK-LABEL: llvm.func @make_filtered_regexp
func.func @make_filtered_regexp() -> !dyn.value {
  // CHECK: llvm.mlir.addressof @match_a
  // CHECK-NEXT: [[UNITS:%[0-9]+]] = llvm.mlir.addressof @[[GLOBAL]]
  // CHECK: llvm.call @tsllvm_rt_regexp_new({{.*}}, [[UNITS]])
  %regexp = dyn.regexp.new @match_a, "a", 0, 2, 0, 0, "", "\00\00\00\00\00\00\00\00\00\00\00\00\02\00\00\00\00\00\00\00\00\00\00\00\00\00\00\00\00\00\00\00\00"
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

// RUN: %tsllvm emit-mlir %e2e/regexp/regexp-protocols.js | FileCheck %s --check-prefix=PROTOCOL
// PROTOCOL: dyn.string "match"
// PROTOCOL: dyn.object.get
// PROTOCOL: dyn.invoke
// PROTOCOL: dyn.string "split"
// PROTOCOL: dyn.invoke
// PROTOCOL: dyn.string "search"
// PROTOCOL: dyn.invoke
// PROTOCOL: dyn.string "replace"
// PROTOCOL: dyn.invoke
// PROTOCOL: dyn.is_exception
// PROTOCOL: dyn.string "replaceAll"
// PROTOCOL: dyn.invoke
// PROTOCOL: dyn.string "matchAll"
// PROTOCOL: dyn.invoke
// PROTOCOL: dyn.realm.get "Symbol"
// PROTOCOL: dyn.string "next"
// PROTOCOL: dyn.invoke
// PROTOCOL: dyn.intrinsic.pristine [[REGEXP:[1-9][0-9]*]]
// PROTOCOL: dyn.realm.get "RegExp"
// PROTOCOL: dyn.intrinsic.call [[REGEXP]]
// PROTOCOL: dyn.intrinsic.pristine [[REGEXP]]
// PROTOCOL: dyn.construct

// RUN: %tsllvm emit-mlir %e2e/regexp/regexp-constructor-syntax.js | FileCheck %s --check-prefix=SYNTAX
// SYNTAX: dyn.throw_error SyntaxError, "Invalid regular expression: /\ED\A0\80(/gi: Unterminated group"
// SYNTAX: dyn.throw_error SyntaxError, "Invalid flags supplied to RegExp constructor '\ED\BF\BF'"
// SYNTAX: dyn.throw_error SyntaxError, "Invalid regular expression: /(?i-i:a)/: Repeated flag in flag group"
// SYNTAX: dyn.regexp.require
