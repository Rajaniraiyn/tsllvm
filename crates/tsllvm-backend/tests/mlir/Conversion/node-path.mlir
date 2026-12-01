// RUN: %tsllvm build %e2e/node-path/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/node-path/main.mjs --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=LINK --implicit-check-not=dynamic_dispatcher
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_path(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_path_win32(

// LINK-LABEL: define {{.*}}i32 @main(
