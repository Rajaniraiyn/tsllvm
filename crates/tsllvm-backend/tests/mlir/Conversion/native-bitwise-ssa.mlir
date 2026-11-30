// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s

// CHECK-LABEL: llvm.func @native(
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
