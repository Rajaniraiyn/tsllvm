// RUN: %tsllvm build %e2e/heap/synchronous-memory-ceiling.js --emit=mlir-llvm -O0 -o - | FileCheck %s --check-prefix=LOOP
// RUN: %tsllvm build %e2e/../../bench/int32-loop.js --emit=mlir-llvm -O2 -o - | FileCheck %s --check-prefix=SCALAR --implicit-check-not=tsllvm_rt_heap_poll

// LOOP: llvm.call @tsllvm_rt_heap_poll_due()
// LOOP: llvm.cond_br
// LOOP: llvm.call @tsllvm_rt_heap_poll(
// SCALAR: llvm.func

// RUN: %tsllvm build %e2e/heap/function-memory-ceiling.js --emit=mlir-llvm -O2 -o - | FileCheck %s --check-prefix=CALLER
// CALLER: llvm.call @tsllvm_rt_heap_push_frame(
// CALLER: llvm.call @tsllvm_rt_heap_pop_frame(

// RUN: %tsllvm build %e2e/heap/await-resume-roots.js --emit=mlir-llvm -O2 -o - | FileCheck %s --check-prefix=AWAIT
// AWAIT: llvm.call @tsllvm_rt_heap_resume_poll_due(
// AWAIT: llvm.call @tsllvm_rt_heap_poll(

// RUN: %tsllvm build %e2e/heap/generator-resume-roots.js --emit=mlir-llvm -O2 -o - | FileCheck %s --check-prefix=GENERATOR
// GENERATOR-DAG: llvm.call @tsllvm_rt_invoke_generator_resume(
// GENERATOR-DAG: llvm.call @tsllvm_rt_heap_resume_poll_due(
