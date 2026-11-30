// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: %tsllvm emit-mlir %e2e/regexp/regexp-dynamic.js | FileCheck %s --check-prefix=FRONTEND

// FRONTEND: dyn.regexp.dynamic
// FRONTEND-NEXT: {{.*}}dyn.is_exception

// CHECK: llvm.func @tsllvm_regexp_compile_v1
// CHECK-LABEL: llvm.func @compile
func.func @compile(%pattern: !dyn.value, %flags: !dyn.value) -> !dyn.value {
  // CHECK: llvm.mlir.addressof @tsllvm_regexp_compile_v1
  // CHECK: llvm.call @tsllvm_rt_regexp_dynamic
  %rx = dyn.regexp.dynamic %pattern, %flags, 1
  return %rx : !dyn.value
}
