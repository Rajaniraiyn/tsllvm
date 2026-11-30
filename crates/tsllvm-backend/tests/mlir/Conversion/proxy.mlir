// RUN: tsllvm-opt %s --canonicalize --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=LAYOUT
// RUN: %tsllvm build %e2e/proxy/proxy-invocation.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI

// LAYOUT-LABEL: llvm.func @ordinary_literal
// LAYOUT-NOT: llvm.call
// LAYOUT: llvm.return %arg0
func.func @ordinary_literal(%value: !dyn.value) -> !dyn.value {
  %key = dyn.string "value"
  %obj = dyn.object.new
  %defined = dyn.object.define %obj, %key, %value, 0
  %read = dyn.object.get %defined, %key
  return %read : !dyn.value
}

// LAYOUT-LABEL: llvm.func @unknown_receiver
// LAYOUT: llvm.call @tsllvm_rt_object_get
// LAYOUT: llvm.return
func.func @unknown_receiver(%value: !dyn.value) -> !dyn.value {
  %key = dyn.string "value"
  %read = dyn.object.get %value, %key
  return %read : !dyn.value
}

// ABI-LABEL: llvm.func @tsjs_main
// ABI: llvm.call @tsllvm_rt_construct
// ABI: llvm.call @tsllvm_rt_invoke
