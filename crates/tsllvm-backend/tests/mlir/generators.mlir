// RUN: %tsllvm emit-mlir %e2e/iterators/generators.js | tsllvm-opt --tsllvm-split-suspensions | FileCheck %s --check-prefix=SPLIT
// RUN: %tsllvm build %e2e/iterators/generators.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// SPLIT-DAG: dyn.frame.create
// SPLIT-DAG: dyn.frame.save
// SPLIT-DAG: dyn.frame.restore
// SPLIT-DAG: dyn.frame.suspend
// SPLIT-DAG: func.func private @{{.*}}.resume(
// SPLIT-DAG: dyn.delegate.step
// ABI-DAG: llvm.call @tsllvm_rt_frame_create({{.*}}) : (i64, !llvm.ptr, i64) -> i64
// ABI-DAG: llvm.call @tsllvm_rt_frame_suspend
// ABI-DAG: llvm.call @tsllvm_rt_delegate_step
