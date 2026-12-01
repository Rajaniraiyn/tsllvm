// RUN: %tsllvm build %e2e/bindings/numeric-closure-cells.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ON
// RUN: %tsllvm emit-mlir %e2e/bindings/numeric-closure-cells.js | tsllvm-opt --canonicalize --tsllvm-localize-entry-slots --mem2reg --canonicalize --cse '--tsllvm-lower-to-llvm=closed-call-facts=false' | FileCheck %s --check-prefix=OFF

// ON-LABEL: llvm.func @tsjs_accumulator_{{[0-9]+}}(
// ON: llvm.call @tsllvm_rt_cell_alloc
// ON: llvm.store {{.*}} : i32, !llvm.ptr
// ON-LABEL: llvm.func @tsjs_closure.{{[0-9]+}}(
// ON: llvm.load {{.*}} : !llvm.ptr -> i32
// ON-NOT: llvm.call @tsllvm_rt_binary
// ON: llvm.fmul
// ON-NOT: llvm.call @tsllvm_rt_binary
// ON: llvm.fadd
// ON-NOT: llvm.call @tsllvm_rt_binary
// ON: llvm.and {{.*}} : i32
// ON: llvm.store {{.*}} : i32, !llvm.ptr

// ON-LABEL: llvm.func @tsjs_escaping_{{[0-9]+}}(
// ON: llvm.call @tsllvm_rt_cell(
// ON-LABEL: llvm.func @tsjs_closure.{{[0-9]+}}(
// ON: llvm.call @tsllvm_rt_binary_add
// ON-LABEL: llvm.func @tsjs_optional_{{[0-9]+}}(
// ON: llvm.call @tsllvm_rt_cell(
// ON-LABEL: llvm.func @tsjs_closure.{{[0-9]+}}(
// ON: llvm.call @tsllvm_rt_binary_add

// OFF-LABEL: llvm.func @tsjs_accumulator_{{[0-9]+}}(
// OFF: llvm.call @tsllvm_rt_cell(
// OFF-LABEL: llvm.func @tsjs_closure.{{[0-9]+}}(
// OFF: llvm.load {{.*}} : !llvm.ptr -> i64
// OFF: llvm.call @tsllvm_rt_binary_mul
