// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=TYPED
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=BOXED
// RUN: %tsllvm build %e2e/bindings/typed-cell-layouts.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SOURCE

// TYPED-LABEL: llvm.func @entry(
// TYPED: llvm.store {{.*}} : i32, !llvm.ptr
// TYPED: llvm.store {{.*}} : f64, !llvm.ptr
// TYPED: llvm.store {{.*}} : i1, !llvm.ptr
// TYPED: llvm.store {{.*}} : !llvm.ptr, !llvm.ptr
// TYPED: llvm.load {{.*}} : !llvm.ptr -> i32
// TYPED: llvm.sitofp {{.*}} : i32 to f64
// BOXED-LABEL: llvm.func @entry(
// BOXED: llvm.store {{.*}} : i64, !llvm.ptr
// BOXED: llvm.store {{.*}} : i64, !llvm.ptr
// BOXED: llvm.store {{.*}} : i64, !llvm.ptr
// BOXED: llvm.store {{.*}} : i64, !llvm.ptr
// BOXED: llvm.load {{.*}} : !llvm.ptr -> i64
func.func @entry(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %count: i64, %new_target: !dyn.value) -> !dyn.value {
  %a = dyn.capture %self, 0 {environment = @entry} : !dyn.ref
  %b = dyn.capture %self, 1 {environment = @entry} : !dyn.ref
  %c = dyn.capture %self, 2 {environment = @entry} : !dyn.ref
  %d = dyn.capture %self, 3 {environment = @entry} : !dyn.ref
  %negative = dyn.number -7.0
  %nan = dyn.number 0x7FF8000000000000
  %yes = dyn.bool true
  %label = dyn.string "text"
  dyn.store %negative, %a
  dyn.store %nan, %b
  dyn.store %yes, %c
  dyn.store %label, %d
  %value = dyn.load %a
  return %value : !dyn.value
}

// TYPED-LABEL: llvm.func @create(
// TYPED-COUNT-4: llvm.call @tsllvm_rt_cell_alloc
// TYPED-COUNT-4: llvm.call @tsllvm_rt_capture_set_ref
// BOXED-LABEL: llvm.func @create(
// BOXED-NOT: llvm.call @tsllvm_rt_cell_alloc
// BOXED-COUNT-4: llvm.call @tsllvm_rt_cell(
func.func @create() -> !dyn.value {
  %hole = dyn.hole
  %undefined = dyn.undefined
  %zero = dyn.number 0.0
  %minus_zero = dyn.number -0.0
  %no = dyn.bool false
  %empty = dyn.string ""
  %a = dyn.cell %undefined
  %b = dyn.cell %hole
  %c = dyn.cell %hole
  %d = dyn.cell %hole
  dyn.store %zero, %a
  dyn.store %minus_zero, %b
  dyn.store %no, %c
  dyn.store %empty, %d
  %f = dyn.closure @entry, "", "", 0, false (%a, %b, %c, %d) : (!dyn.ref, !dyn.ref, !dyn.ref, !dyn.ref) -> !dyn.value
  return %f : !dyn.value
}

// SOURCE-LABEL: llvm.func @tsjs_cells_
// SOURCE-COUNT-4: llvm.call @tsllvm_rt_cell_alloc(
// SOURCE-LABEL: llvm.func @tsjs_mapped_
// SOURCE-NOT: llvm.call @tsllvm_rt_cell_alloc(
// SOURCE: llvm.call @tsllvm_rt_arguments_map
