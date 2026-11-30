// RUN: %tsllvm build %e2e/control/using-blocks.js --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/control/using-blocks.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LLVM

// DYN: dyn.disposal.open false
// DYN: dyn.disposal.add
// DYN: dyn.disposal.close {{.*}}, true, false
// DYN: dyn.disposal.open true
// DYN: dyn.disposal.add
// DYN: dyn.disposal.close {{.*}}, true, true

// LLVM: llvm.call @tsllvm_rt_disposal_scope_open
// LLVM: llvm.call @tsllvm_rt_disposal_scope_add
// LLVM: llvm.call @tsllvm_rt_disposal_scope_close
