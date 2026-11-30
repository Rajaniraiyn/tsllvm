// RUN: %tsllvm build %e2e/async/await-using-loops.js --emit=dyn -o - | FileCheck %s
// RUN: %tsllvm build %e2e/async/await-using-loops.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LLVM

// CHECK: dyn.disposal.open true
// CHECK: dyn.disposal.add_async
// CHECK: dyn.disposal.begin_async
// CHECK: dyn.disposal.advance
// CHECK: dyn.await
// CHECK: dyn.disposal.add_async
// CHECK: dyn.disposal.advance
// CHECK: dyn.await
// CHECK: dyn.iterator.close
// CHECK: dyn.disposal.add_async

// LLVM: llvm.call @tsllvm_rt_disposal_scope_add_async
// LLVM: llvm.call @tsllvm_rt_disposal_scope_advance
