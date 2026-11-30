// RUN: %tsllvm build %e2e/bindings/native-call-signatures.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SOURCE
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=MLIR

// SOURCE-LABEL: llvm.func @tsjs_main(
// SOURCE: llvm.call @tsjs_closure.1({{.*}}) : (i32, f64, i1, !llvm.ptr) -> i64
// SOURCE-LABEL: llvm.func @tsjs_closure.1(
// SOURCE: llvm.fadd
// SOURCE-LABEL: llvm.func @tsjs_forward_{{[0-9]+}}(
// SOURCE: llvm.call @tsjs_closure.3({{.*}}) : (i64, i1) -> i64

// MLIR-LABEL: llvm.func @mixed(
// MLIR-SAME: %{{[^:]+}}: i64
func.func private @mixed(%value: !dyn.value) -> !dyn.value {
  return %value : !dyn.value
}

// MLIR-LABEL: llvm.func @both_int32(
// MLIR-SAME: %{{[^:]+}}: i32
func.func private @both_int32(%value: !dyn.value) -> !dyn.value {
  return %value : !dyn.value
}

// MLIR-LABEL: llvm.func @test(
func.func @test(%opaque: !dyn.value) -> !dyn.value {
  %one = dyn.number 1.0
  %two = dyn.number 2.0
  %a = func.call @mixed(%one) : (!dyn.value) -> !dyn.value
  %b = func.call @mixed(%opaque) : (!dyn.value) -> !dyn.value
  %c = func.call @both_int32(%one) : (!dyn.value) -> !dyn.value
  %d = func.call @both_int32(%two) : (!dyn.value) -> !dyn.value
  return %d : !dyn.value
}
