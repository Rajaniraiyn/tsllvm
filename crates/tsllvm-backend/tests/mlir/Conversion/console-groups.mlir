// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s

// CHECK: llvm.mlir.global private constant @{{.*}}("outer\0A\00")
// CHECK-LABEL: llvm.func @groups
func.func @groups(%label: !dyn.value) {
  %heading = dyn.string "outer"
  // CHECK: llvm.call @tsllvm_rt_console_write_grouped
  // CHECK-NEXT: llvm.call @tsllvm_rt_console_group()
  dyn.print(%heading) {method = #dyn.console_method<group>}
  %yes = dyn.bool true
  // CHECK-NOT: llvm.call @tsllvm_rt_console{{.*}}(
  dyn.print(%yes) {method = #dyn.console_method<assert>}
  // CHECK: %[[GROUPED:.*]] = llvm.mlir.constant(1 : i32)
  // CHECK-NEXT: %[[RESET:.*]] = llvm.mlir.constant(1 : i32)
  // CHECK-NEXT: llvm.call @tsllvm_rt_console_count(%[[RESET]], %arg0, %[[GROUPED]])
  dyn.print(%label) {method = #dyn.console_method<countReset>}
  // CHECK-NEXT: llvm.call @tsllvm_rt_console_group_end()
  dyn.print() {method = #dyn.console_method<groupEnd>}
  // CHECK-NEXT: llvm.return
  return
}
