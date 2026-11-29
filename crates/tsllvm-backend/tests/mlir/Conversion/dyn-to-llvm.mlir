// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s

// CHECK-DAG: llvm.mlir.global internal @tsjs.g.counter(-1688849860263936 : i64)
dyn.global @counter

// CHECK-LABEL: llvm.func @tsjs_add(%{{.*}}: i64, %{{.*}}: i64) -> i64
func.func @tsjs_add(%a: !dyn.value, %b: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_binary_add(%{{.*}}, %{{.*}}) : (i64, i64) -> i64
  %r = dyn.binary "add" %a, %b
  return %r : !dyn.value
}

// CHECK-LABEL: llvm.func @tsjs_main()
func.func @tsjs_main() {
  // CHECK: llvm.alloca %{{.*}} x i64
  %slot = dyn.local
  // 1.0 is 0x3FF0000000000000
  // CHECK: llvm.mlir.constant(4607182418800017408 : i64)
  %one = dyn.number 1.0
  // NaN is canonicalized to 0x7FF8000000000000.
  // CHECK: llvm.mlir.constant(9221120237041090560 : i64)
  %nan = dyn.number 0xFFF8000000000001
  dyn.store %one, %slot
  %v = dyn.load %slot
  %g = dyn.global_ref @counter
  // CHECK: llvm.mlir.addressof @tsjs.g.counter
  dyn.store %v, %g
  // CHECK: llvm.call @tsllvm_rt_string_lit
  %s = dyn.string "hi"
  // CHECK: llvm.call @tsllvm_rt_truthy
  // CHECK: llvm.icmp "ne"
  %c = dyn.truthy %v
  cf.cond_br %c, ^yes, ^no
^yes:
  // CHECK: llvm.call @tsllvm_rt_print_begin()
  // CHECK: llvm.call @tsllvm_rt_print_arg
  // CHECK: llvm.call @tsllvm_rt_print_arg
  // CHECK: llvm.call @tsllvm_rt_print_end()
  dyn.print(%s, %nan)
  cf.br ^no
^no:
  return
}

// CHECK-LABEL: llvm.func @throws()
func.func @throws() {
  // CHECK: llvm.call @tsllvm_rt_throw_error
  // CHECK-NEXT: llvm.unreachable
  dyn.throw_error "ReferenceError", "x is not defined"
}
