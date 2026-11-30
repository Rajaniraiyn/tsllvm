// RUN: %tsllvm build %e2e/control/exception-uncaught-cjs-primitive.cjs --emit=mlir-llvm -o - | FileCheck %s

// CHECK: llvm.call @tsllvm_rt_exception_site()
// CHECK: llvm.call @tsllvm_rt_take_exception()
// CHECK: llvm.call @tsllvm_rt_resume_raise
// CHECK: llvm.call @tsllvm_rt_raise_at
