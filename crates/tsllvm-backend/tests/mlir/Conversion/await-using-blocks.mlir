// RUN: %tsllvm build %e2e/async/await-using-blocks.js --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/async/await-using-blocks.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LLVM

// DYN: dyn.disposal.open true
// DYN: dyn.disposal.add
// DYN: dyn.disposal.add_async
// DYN: dyn.disposal.begin_async
// DYN: dyn.disposal.advance
// DYN: dyn.disposal.done
// DYN: dyn.await

// LLVM: llvm.call @tsllvm_rt_disposal_scope_add
// LLVM: llvm.call @tsllvm_rt_disposal_scope_add_async
// LLVM: llvm.call @tsllvm_rt_disposal_scope_begin_async
// LLVM: llvm.call @tsllvm_rt_disposal_scope_advance
