// RUN: %tsllvm build %e2e/modules/top-level-await/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/modules/top-level-await/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LLVM
// RUN: %tsllvm build %e2e/modules/top-level-await-rejection/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=IMPORT
//
// DYN-LABEL: func.func @mod0.eval
// DYN: dyn.async.start
// DYN: dyn.async_iterator.open
// DYN: dyn.await
// DYN-LABEL: func.func @mod0.prepare()
// DYN: dyn.builtin.link
// DYN-LABEL: func.func @mod1.prepare()
// DYN-NOT: dyn.builtin.link
// DYN: return
// DYN-LABEL: func.func @tsjs_main
// DYN: dyn.module.define 0, @mod0.eval, @mod0.prepare, true, false, 2
// DYN: dyn.module.edge 0, 0, 1
// DYN: dyn.module.define 1, @mod1.eval, @mod1.prepare, true, false, 1
// DYN: dyn.module.entry 0
// DYN-NEXT: dyn.async.drain true
//
// LLVM-LABEL: llvm.func @mod0.eval()
// LLVM: llvm.call @tsllvm_rt_async_frame
// LLVM: llvm.call @tsllvm_rt_async_run
// LLVM-LABEL: llvm.func @tsjs_main
// LLVM: llvm.call @tsllvm_rt_module_define
// LLVM: llvm.call @tsllvm_rt_module_entry
// LLVM: llvm.call @tsllvm_rt_async_drain
//
// IMPORT: llvm.call @tsllvm_rt_module_import
// IMPORT: llvm.call @tsllvm_rt_module_evaluate
//
// RUN: %tsllvm build %e2e/modules/top-level-await-stalled/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=STALLED --strict-whitespace
//
// STALLED: Warning: Detected unsettled top-level await at {{[^"]*}}plain.mjs:1\0A/* \F0\9F\98\80 */ const waiting = await new Promise(() => {});\0A                         ^
// STALLED: llvm.call @tsllvm_rt_module_await_location
// STALLED: llvm.call @tsllvm_rt_async_park
