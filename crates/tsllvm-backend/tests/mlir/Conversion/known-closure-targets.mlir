// RUN: %tsllvm build %e2e/bindings/known-closure-targets.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ON
// RUN: %tsllvm emit-mlir %e2e/bindings/known-closure-targets.js | tsllvm-opt --canonicalize --tsllvm-localize-entry-slots --mem2reg --canonicalize --cse '--tsllvm-lower-to-llvm=direct-closure-calls=false' | FileCheck %s --check-prefix=OFF

// ON-LABEL: llvm.func @tsjs_main(
// ON: llvm.mlir.addressof @tsjs_closure.{{[0-9]+}}.entry
// ON: llvm.call @tsllvm_rt_invoke_known
// ON: llvm.call @tsllvm_rt_invoke_inline
// OFF-LABEL: llvm.func @tsjs_main(
// OFF-NOT: llvm.call @tsllvm_rt_invoke_known
// OFF-COUNT-5: llvm.call @tsllvm_rt_invoke_inline
