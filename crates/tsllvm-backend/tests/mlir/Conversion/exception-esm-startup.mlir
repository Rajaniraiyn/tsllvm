// RUN: %tsllvm build %e2e/control/exception-uncaught-esm-primitive.mjs --emit=mlir-llvm -o - | FileCheck %s

// CHECK-LABEL: llvm.func @tsjs_main()
// CHECK: llvm.call @tsllvm_rt_report_esm_exception()
// CHECK-NEXT: llvm.unreachable
