// RUN: %tsllvm build %e2e/strings/tagged-templates.js --emit=mlir-llvm -o - | FileCheck %s

// CHECK: llvm.call @tsllvm_rt_builtin_template_object
// CHECK: llvm.call @tsllvm_rt_invoke
