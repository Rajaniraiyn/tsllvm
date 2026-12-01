// RUN: %tsllvm build %e2e/control/exception-uncaught-cjs-primitive.cjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/control/exception-uncaught-cjs-primitive.cjs --emit=dyn -o - | FileCheck %s --check-prefix=EXCERPT

// CHECK: llvm.call @tsllvm_rt_exception_site()
// CHECK: llvm.call @tsllvm_rt_take_exception()
// CHECK: llvm.call @tsllvm_rt_resume_raise
// CHECK: llvm.call @tsllvm_rt_raise_at

// EXCERPT: dyn.raise_at {{.*}}, "\0A[[FILE:[^"]*exception-uncaught-cjs-primitive.cjs]]:3\0A\09throw 23n;\0A\09^\0A" loc("[[FILE]]":3:2)
