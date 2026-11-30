// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: %tsllvm build %e2e/json/intrinsic-reachability.js --emit=mlir-llvm -O0 -o - | FileCheck %s --check-prefix=DIRECT --implicit-check-not=tsllvm_rt_intrinsic_call
// RUN: %tsllvm build %e2e/json/intrinsic-reachability.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=LINKED --implicit-check-not=@json_parse --implicit-check-not=@json_stringify --implicit-check-not=@init_core_intrinsics

// DIRECT-LABEL: llvm.func @tsjs_main
// DIRECT: llvm.call @tsllvm_rt_builtin_JSON_isRawJSON
// LINKED-LABEL: define {{.*}}@main(
// LINKED: call {{.*}}@write(

// CHECK-LABEL: llvm.func @json_parse
func.func @json_parse(%source: !dyn.value, %reviver: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_builtin_JSON_parse
  %result = dyn.intrinsic.call 75 (%source, %reviver)
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @json_stringify
func.func @json_stringify(%value: !dyn.value, %replacer: !dyn.value, %space: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_builtin_JSON_stringify
  %result = dyn.intrinsic.call 76 (%value, %replacer, %space)
  return %result : !dyn.value
}

// CHECK-LABEL: llvm.func @json_stringify_record
func.func @json_stringify_record(%key: !dyn.value, %value: !dyn.value) -> !dyn.value {
  // CHECK: llvm.call @tsllvm_rt_builtin_json_stringify_record
  %result = dyn.intrinsic.call 79 (%key, %value)
  return %result : !dyn.value
}

// RUN: %tsllvm build %e2e/json/json-callbacks.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=BUILDER
// BUILDER-DAG: llvm.call @tsllvm_rt_builtin_JSON_stringify
// BUILDER-DAG: llvm.call @tsllvm_rt_builtin_JSON_parse
