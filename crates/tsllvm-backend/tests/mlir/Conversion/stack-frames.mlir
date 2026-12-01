// RUN: tsllvm-opt %s --canonicalize --cse --tsllvm-lower-to-llvm --mlir-print-debuginfo | FileCheck %s --implicit-check-not='unused.mjs'

func.func @example() -> !dyn.value {
  %unused = dyn.stack.site "unused", loc("unused.mjs":1:1)
  %pc = dyn.stack.site "capture", loc("example.mjs":2:13) {utf16_column = 11 : i32}
  %other = dyn.stack.site "capture", loc("example.mjs":3:13) {async_frame, utf16_column = 11 : i32}
  %text = dyn.stack.format_frame %pc
  %otherText = dyn.stack.format_frame %other {bare}
  dyn.print(%otherText)
  return %text : !dyn.value
}

// CHECK-DAG: llvm.func @tsllvm_rt_stack_format_frame(!llvm.ptr) -> i64
// CHECK-DAG: llvm.func @tsllvm_rt_stack_format_call_site(!llvm.ptr) -> i64
// CHECK-DAG: llvm.mlir.global private constant @[[ROW:[^ (]+]]("\07\00\00\00\02\00\00\00\0{{[bB]}}\00\00\00\00\00\00\00captureexample.mjs\00")
// CHECK-DAG: llvm.mlir.global private constant @[[OTHER:[^ (]+]]("\07\00\00\00\03\00\00\00\0{{[bB]}}\00\00\00\01\00\00\00captureexample.mjs\00")
// CHECK-LABEL: llvm.func @example
// CHECK: %[[PC:.*]] = llvm.mlir.addressof @[[ROW]] : !llvm.ptr loc(#[[SOURCE:loc[0-9]+]])
// CHECK: llvm.call @tsllvm_rt_stack_format_frame(%[[PC]])
// CHECK: llvm.call @tsllvm_rt_stack_format_call_site
// CHECK: #[[SOURCE]] = loc("example.mjs":2:13)
