// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm='guard-array-methods=false' | FileCheck %s --check-prefix=GENERIC
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/arrays/arrays-methods.js --pipeline='builtin.module(tsllvm-lower-to-llvm{guard-array-methods=false})' -o "$tmp/arrays" && "$tmp/arrays" > "$tmp/native" && node %e2e/arrays/arrays-methods.js > "$tmp/oracle" && cmp "$tmp/oracle" "$tmp/native"

// CHECK-LABEL: llvm.func @array_literal(
func.func @array_literal(%element: !dyn.value, %source: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_array_new()
  %array = dyn.array.new
  // CHECK: llvm.call @tsllvm_rt_array_elide
  %hole = dyn.array.elide %array
  // CHECK: llvm.call @tsllvm_rt_array_append
  %appended = dyn.array.append %array, %element
  // CHECK: llvm.call @tsllvm_rt_array_spread
  %spread = dyn.array.spread %array, %source, "source is not iterable"
  return %spread : !dyn.value
}

// CHECK-LABEL: llvm.func @array_method(
// GENERIC-LABEL: llvm.func @array_method(
func.func @array_method(%array: !dyn.value, %key: !dyn.value, %element: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_array_method
  // GENERIC: llvm.call @tsllvm_rt_object_get
  %method = dyn.array.method %array, %key, 0
  // CHECK: llvm.call @tsllvm_rt_array_invoke
  // GENERIC: llvm.call @tsllvm_rt_invoke
  %result = dyn.array.invoke %method, %array(%element) "array.push", 0
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @array_constructor(
func.func @array_constructor(%length: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_array_constructor()
  %constructor = dyn.array.constructor
  // CHECK: llvm.call @tsllvm_rt_construct
  %result = dyn.construct %constructor(%length) "Array"
  return %result : !dyn.value
}

// RUN: %tsllvm build %e2e/console/format.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=PRISTINE
// PRISTINE-LABEL: llvm.func @tsjs_main
// PRISTINE-COUNT-2: llvm.call @tsllvm_rt_array_direct
