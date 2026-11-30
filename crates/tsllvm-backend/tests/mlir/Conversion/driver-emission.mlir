// RUN: %tsllvm build %e2e/tooling/driver.js --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/tooling/driver.js --emit=mlir-llvm -o - --pipeline='builtin.module(mem2reg,canonicalize,cse,tsllvm-lower-to-llvm)' | FileCheck %s --check-prefix=LOWERED
// RUN: %tsllvm build %e2e/tooling/driver.js --emit=llvm-ir -o - -Oz | FileCheck %s --check-prefix=LLVM

// DYN: func.func @tsjs_main
// DYN: dyn.print
// LOWERED: llvm.func @tsjs_main
// LOWERED: llvm.call @tsllvm_rt_console(
// LLVM: target datalayout = "{{[^"]+}}"
// LLVM-NEXT: target triple =
// LLVM: define{{.*}} @main(
// LLVM: ret i32 0
// LLVM: attributes #{{[0-9]+}} = { {{.*}}minsize{{.*}}optsize
