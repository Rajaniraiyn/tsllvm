// RUN: %tsllvm build %e2e/objects/error-is-error.js --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/objects/error-is-error.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LLVM

// DYN: dyn.string "isError"
// DYN: dyn.object.get
// DYN: dyn.invoke
// LLVM: llvm.call @tsllvm_rt_invoke
