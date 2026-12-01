// RUN: %tsllvm build %e2e/bindings/native-call-signatures.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SOURCE
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=MLIR
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=OFF
// RUN: %tsllvm build %e2e/bindings/native-call-signatures.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=WEIGHTS
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=native-call-contracts=false exception-branch-weights=false' | FileCheck %s --check-prefix=CONTRACTS-OFF --implicit-check-not=llvm.noundef --implicit-check-not=weights

// SOURCE-LABEL: llvm.func @tsjs_main(
// SOURCE: llvm.call @tsjs_closure.1({{.*}}) : (i32, f64, i1, !llvm.ptr) -> i64
// SOURCE-LABEL: llvm.func @tsjs_closure.1(
// SOURCE-SAME: !llvm.ptr {llvm.nonnull, llvm.noundef}
// SOURCE: llvm.fadd
// SOURCE-LABEL: llvm.func @tsjs_forward_{{[0-9]+}}(
// SOURCE: llvm.call @tsjs_closure.3({{.*}}) : (i64, i1) -> i64

// MLIR-LABEL: llvm.func @mixed(
// MLIR-SAME: %{{[^:]+}}: i64
func.func private @mixed(%value: !dyn.value) -> !dyn.value {
  return %value : !dyn.value
}

// MLIR-LABEL: llvm.func @both_int32(
// MLIR-SAME: %{{[^:]+}}: i32 {llvm.noundef, llvm.range = #llvm.constant_range<i32, 1, 3>}) -> (i32 {llvm.noundef})
// MLIR-NEXT: llvm.return %{{[^ ]+}} : i32
// CONTRACTS-OFF-LABEL: llvm.func @both_int32(
// CONTRACTS-OFF-SAME: %{{[^:]+}}: i32) -> i32
// OFF-LABEL: llvm.func @both_int32(
// OFF-SAME: %{{[^:]+}}: i64) -> i64
func.func private @both_int32(%value: !dyn.value) -> !dyn.value {
  return %value : !dyn.value
}

// The initial operand is reboxed when the argument ABI narrows. The load
// needs that proof to narrow the result and select a typed cell. The join
// must keep ignoring the incompatible value from the dead edge.
// MLIR-LABEL: llvm.func @through_cell(
// MLIR-SAME: %{{[^:]+}}: i32 {llvm.noundef{{.*}}) -> (i32 {llvm.noundef})
// MLIR: llvm.call @tsllvm_rt_cell_alloc
// MLIR: llvm.load {{.*}} : !llvm.ptr -> i32
func.func private @through_cell(%value: !dyn.value) -> !dyn.value {
  %cell = dyn.cell %value
  %live = arith.constant true
  cf.cond_br %live, ^read, ^dead
^read:
  %loaded = dyn.load %cell
  cf.br ^join(%loaded : !dyn.value)
^dead:
  %text = dyn.string "unreachable"
  cf.br ^join(%text : !dyn.value)
^join(%result: !dyn.value):
  return %result : !dyn.value
}

// MLIR-LABEL: llvm.func @maybe_throw(
// MLIR-SAME: -> i64
func.func private @maybe_throw(%fail: i1) -> !dyn.value {
  cf.cond_br %fail, ^exception, ^normal
^exception:
  dyn.return_exception
^normal:
  %two = dyn.number 2.0
  return %two : !dyn.value
}

// MLIR-LABEL: llvm.func @exception_edge(
// MLIR: llvm.cond_br {{.*}}weights({{.*}}1, 2000
func.func @exception_edge(%value: !dyn.value) -> !dyn.value {
  %failed = dyn.is_exception %value
  cf.cond_br %failed, ^exception, ^normal
^exception:
  dyn.return_exception
^normal:
  return %value : !dyn.value
}

// MLIR-LABEL: llvm.func @test(
// MLIR: llvm.call @maybe_throw({{.*}}) : (i1) -> i64
// MLIR: llvm.call @both_int32({{.*}}) : (i32) -> i32
// MLIR: llvm.call @through_cell({{.*}}) : (i32) -> i32
// MLIR: llvm.call @tsllvm_rt_cell_alloc
// MLIR: llvm.store {{.*}} : i32, !llvm.ptr
// MLIR: llvm.load {{.*}} : !llvm.ptr -> i32
// MLIR: llvm.fsub
// MLIR: llvm.load {{.*}} : !llvm.ptr -> i32
// MLIR: llvm.fsub
// OFF-LABEL: llvm.func @test(
// OFF: llvm.call @through_cell({{.*}}) : (i64) -> i64
// OFF: llvm.call @tsllvm_rt_binary_sub
func.func @test(%opaque: !dyn.value, %fail: i1) -> !dyn.value {
  %one = dyn.number 1.0
  %two = dyn.number 2.0
  %a = func.call @mixed(%one) : (!dyn.value) -> !dyn.value
  %b = func.call @mixed(%opaque) : (!dyn.value) -> !dyn.value
  %exception = func.call @maybe_throw(%fail) : (i1) -> !dyn.value
  %c = func.call @both_int32(%one) : (!dyn.value) -> !dyn.value
  %d = func.call @both_int32(%two) : (!dyn.value) -> !dyn.value
  %value = func.call @through_cell(%two) : (!dyn.value) -> !dyn.value
  %cell = dyn.cell %one
  dyn.store %value, %cell
  %reaching = dyn.load %cell
  %delta = dyn.binary sub %reaching, %one
  cf.br ^join
^join:
  %stored = dyn.load %cell
  %result = dyn.binary sub %stored, %delta
  return %result : !dyn.value
}

// WEIGHTS-LABEL: define internal {{.*}} @tsjs_main(
// WEIGHTS: %[[RESULT:[0-9]+]] = call i64 @tsllvm_rt_realm_get(
// WEIGHTS-NEXT: %[[THREW:[0-9]+]] = icmp eq i64 %[[RESULT]], {{-?[0-9]+}}
// WEIGHTS-NEXT: br i1 %[[THREW]], {{.*}}, !prof ![[EXCEPTION:[0-9]+]]
// WEIGHTS: ![[EXCEPTION]] = !{!"branch_weights", i32 1, i32 2000}
