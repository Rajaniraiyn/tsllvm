// RUN: %tsllvm build %e2e/objects/reflect_direct.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=DIRECT --implicit-check-not='llvm.call @tsllvm_rt_intrinsic_pristine'
// RUN: %tsllvm build %e2e/objects/reflect_properties.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=GUARD
// RUN: %tsllvm build %e2e/objects/reflect_invocation.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=INVOKE

// DIRECT-LABEL: llvm.func @tsjs_main
// DIRECT: llvm.call @tsllvm_rt_builtin_Reflect_get
// DIRECT: llvm.call @tsllvm_rt_builtin_Reflect_has
// DIRECT: llvm.call @tsllvm_rt_builtin_Reflect_set
// DIRECT: llvm.call @tsllvm_rt_object_get

// GUARD-LABEL: llvm.func @tsjs_main
// GUARD: llvm.call @tsllvm_rt_intrinsic_pristine
// GUARD: llvm.cond_br
// GUARD: llvm.call @tsllvm_rt_object_get
// GUARD: llvm.call @tsllvm_rt_builtin_Reflect_get
// GUARD: llvm.call @tsllvm_rt_invoke

// INVOKE-LABEL: llvm.func @tsjs_main
// INVOKE: llvm.call @tsllvm_rt_builtin_Reflect_apply
// INVOKE: llvm.call @tsllvm_rt_invoke
// INVOKE: llvm.call @tsllvm_rt_construct
