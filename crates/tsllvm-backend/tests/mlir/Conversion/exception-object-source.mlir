// RUN: %tsllvm build %e2e/control/exception-uncaught-cjs-object.cjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=CJS
// RUN: %tsllvm build %e2e/control/exception-uncaught-esm-object.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ESM

// CJS: llvm.mlir.global {{.*}}exception-uncaught-cjs-object.cjs
// CJS: llvm.call @tsllvm_rt_report_exception()
// CJS: llvm.call @tsllvm_rt_raise_at

// ESM: llvm.call @tsllvm_rt_report_esm_exception()
