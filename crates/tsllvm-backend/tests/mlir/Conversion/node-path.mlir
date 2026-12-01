// RUN: %tsllvm build %e2e/node-path/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/node-path/main.mjs --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=LINK --implicit-check-not=dynamic_dispatcher
// RUN: %tsllvm build %e2e/node-path-alias/main.cjs --emit=dyn -o - | FileCheck %s --check-prefix=ALIAS
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_path(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_path_win32(

// LINK-LABEL: define {{.*}}i32 @main(

// ALIAS-LABEL: func.func @mod0.eval(
// ALIAS: %[[WIN:.*]] = dyn.builtin.get 14, -2
// ALIAS-NEXT: dyn.is_exception %[[WIN]]
// ALIAS: %[[POSIX:.*]] = dyn.builtin.get 13, -2
// ALIAS-NEXT: dyn.is_exception %[[POSIX]]
