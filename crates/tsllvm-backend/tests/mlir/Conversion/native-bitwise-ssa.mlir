// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=native-word-reuse=false' | FileCheck %s --check-prefix=OFF

// CHECK-LABEL: llvm.func @native(
// CHECK: llvm.call_intrinsic "llvm.fptosi.sat"
// CHECK: llvm.call @tsllvm_rt_number_to_int32({{.*}}) : (f64) -> i32
// CHECK: llvm.shl
// CHECK: llvm.ashr
// CHECK: llvm.lshr
// CHECK: llvm.uitofp {{.*}} : i32 to f64
// CHECK-NOT: llvm.call @tsllvm_rt_binary
func.func @native(%value: f64) -> !dyn.value {
  %box = dyn.box_scalar %value : f64
  %one = dyn.number 1.0
  %left = dyn.binary shl %box, %one
  %signed = dyn.binary sar %left, %one
  %unsigned = dyn.binary shr %signed, %one
  return %unsigned : !dyn.value
}

// CHECK-LABEL: llvm.func @boxed(
// CHECK: llvm.call @tsllvm_rt_binary_shr_wide(
func.func @boxed(%lhs: !dyn.value, %rhs: !dyn.value) -> !dyn.value {
  %result = dyn.binary shr %lhs, %rhs
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @checksum(
// CHECK: ^[[LOOP:bb[0-9]+]]({{.*}}: i32):
// CHECK-NOT: tsllvm_rt_number_to_int32
// CHECK: %[[WORD:[0-9]+]] = llvm.lshr
// CHECK: llvm.uitofp %[[WORD]] : i32 to f64
// CHECK: %[[SUM:[0-9]+]] = llvm.add {{.*}}, %[[WORD]] : i32
// CHECK-NOT: tsllvm_rt_number_to_int32
// CHECK: llvm.cond_br {{.*}}, ^[[LOOP]](%[[SUM]] : i32)
// OFF-LABEL: llvm.func @checksum(
// OFF: llvm.lshr
// OFF: llvm.call @tsllvm_rt_number_to_int32
func.func @checksum(%repeat: i1) -> !dyn.value {
  %zero = dyn.number 0.0
  %negative = dyn.number -1.0
  cf.br ^loop(%zero : !dyn.value)
^loop(%previous: !dyn.value):
  %word = dyn.binary shr %negative, %zero
  %sum = dyn.binary add %previous, %word
  %next = dyn.binary bitor %sum, %zero
  cf.cond_br %repeat, ^loop(%next : !dyn.value), ^done
^done:
  return %word : !dyn.value
}

// CHECK-LABEL: llvm.func @fractional(
// CHECK: llvm.call_intrinsic "llvm.fptosi.sat"
// CHECK: llvm.call @tsllvm_rt_number_to_int32
func.func @fractional(%fraction: f64) -> !dyn.value {
  %box = dyn.box_scalar %fraction : f64
  %zero = dyn.number 0.0
  %bits = dyn.binary bitor %box, %zero
  return %bits : !dyn.value
}
