// RUN: %tsllvm build %e2e/arrays/callback-receiver.js --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/arrays/callback-receiver.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LLVM

// DYN: dyn.string "map"
// DYN: dyn.invoke
// DYN: dyn.string "reduceRight"
// DYN: dyn.invoke
// DYN: dyn.string "find"
// DYN: dyn.invoke
// LLVM: llvm.call @tsllvm_rt_invoke
