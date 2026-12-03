// RUN: %tsllvm build %e2e/node/path/default/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/node/path/default/main.mjs --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=LINK --implicit-check-not=dynamic_dispatcher
// RUN: %tsllvm build %e2e/node/path/alias/main.cjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ALIAS
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_path(
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_path_win32(

// LINK-LABEL: define {{.*}}i32 @main(

// ALIAS-LABEL: llvm.func @mod0.eval(
// ALIAS: %[[WIN_SLOT:[0-9]+]] = llvm.mlir.constant(-2 : i64)
// ALIAS-NEXT: %[[WIN:[0-9]+]] = llvm.call @tsllvm_rt_builtin_path_win32(%[[WIN_SLOT]])
// ALIAS: llvm.icmp "eq" %[[WIN]],
// ALIAS: llvm.call @tsllvm_rt_builtin_path_win32
// ALIAS: %[[POSIX_SLOT:[0-9]+]] = llvm.mlir.constant(-2 : i64)
// ALIAS-NEXT: %[[POSIX:[0-9]+]] = llvm.call @tsllvm_rt_builtin_path_posix(%[[POSIX_SLOT]])
// ALIAS: llvm.icmp "eq" %[[POSIX]],
