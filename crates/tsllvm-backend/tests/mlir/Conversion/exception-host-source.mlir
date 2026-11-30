// RUN: %tsllvm build %e2e/control/exception-uncaught-timer.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=TIMER
// RUN: %tsllvm build %e2e/control/exception-uncaught-top-level-await.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=MODULE

// TIMER: llvm.mlir.global {{.*}}file://{{.*}}exception-uncaught-timer.mjs
// TIMER: llvm.call @tsllvm_rt_raise_at

// MODULE-LABEL: llvm.func @tsjs_main()
// MODULE: llvm.call @tsllvm_rt_module_entry
// MODULE: llvm.call @tsllvm_rt_async_drain
