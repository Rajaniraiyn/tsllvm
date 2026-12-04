// RUN: tsllvm-opt %s --canonicalize --cse --tsllvm-lower-to-llvm --mlir-print-debuginfo | FileCheck %s --implicit-check-not='unused.mjs'

func.func private @callee()

func.func @example() {
  %unused = dyn.stack.site "unused", loc("unused.mjs":1:1)
  %pc = dyn.stack.site "capture", loc("example.mjs":2:13) {utf16_column = 11 : i32, utf16_position = 9 : i32, enclosing_line = 1 : i32, enclosing_column = 2 : i32}
  %other = dyn.stack.site "capture", loc("example.mjs":258:13) {async_frame, utf16_column = 11 : i32}
  %frame = dyn.stack.enter %pc
  func.call @callee() : () -> ()
  dyn.stack.leave %frame
  %otherFrame = dyn.stack.enter %other
  func.call @callee() : () -> ()
  dyn.stack.leave %otherFrame
  return
}

func.func @raise(%value: !dyn.value) {
  dyn.raise_at %value, "line\00^"
  return
}

// CHECK-DAG: llvm.mlir.global private constant @[[ROW:[^ (]+]]("\07\00\00\00\02\00\00\00\0{{[bB]}}\00\00\00\00\00\00\00\09\00\00\00\01\00\00\00\02\00\00\00\00\00\00\00captureexample.mjs\00")
// CHECK-DAG: llvm.mlir.global private constant @[[OTHER:[^ (]+]]("\07\00\00\00\02\01\00\00\0{{[bB]}}\00\00\00\01\00\00\00\{{[fF][fF]}}\{{[fF][fF]}}\{{[fF][fF]}}\{{[fF][fF]}}\00\00\00\00\00\00\00\00\00\00\00\00captureexample.mjs\00")
// CHECK-DAG: llvm.mlir.global private constant @[[EXCERPT:[^ (]+]]("\06\00\00\00line\00^\00")
// CHECK-LABEL: llvm.func @example
// CHECK: %[[PC:.*]] = llvm.mlir.addressof @[[ROW]] : !llvm.ptr loc(#[[SOURCE:loc[0-9]+]])
// CHECK: %[[OTHER_PC:.*]] = llvm.mlir.addressof @[[OTHER]] : !llvm.ptr
// CHECK: llvm.call @tsllvm_rt_stack_enter(%{{[^,]+}}, %[[PC]],
// CHECK: llvm.call @tsllvm_rt_stack_enter(%{{[^,]+}}, %[[OTHER_PC]],
// CHECK-LABEL: llvm.func @raise
// CHECK: %[[SITE:.*]] = llvm.mlir.addressof @[[EXCERPT]] : !llvm.ptr
// CHECK: llvm.call @tsllvm_rt_raise_at({{.*}}, %[[SITE]])
// CHECK: #[[SOURCE]] = loc("example.mjs":2:13)
