// RUN: %tsllvm build %e2e/modules/realm_this.js --script --emit=dyn -o - | FileCheck %s --check-prefix=SCRIPT
// RUN: %tsllvm build %e2e/objects/core_primitive_constructors.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=CONSTRUCT
// RUN: %tsllvm build %e2e/objects/core_object_builtins.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=OBJECT
// RUN: %tsllvm build %e2e/strings/core_string_methods.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=METHOD
// RUN: %tsllvm build %e2e/numbers/core_number_formatting.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=METHOD
// RUN: %tsllvm build %e2e/objects/core_symbol_properties.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SYMBOL

// CONSTRUCT-LABEL: llvm.func @tsjs_main
// CONSTRUCT: llvm.call @tsllvm_rt_realm_get
// CONSTRUCT: llvm.call @tsllvm_rt_construct

// OBJECT-LABEL: llvm.func @tsjs_main
// OBJECT: llvm.call @tsllvm_rt_object_get
// OBJECT: llvm.call @tsllvm_rt_invoke
// OBJECT: llvm.call @tsllvm_rt_intrinsic_pristine

// METHOD-LABEL: llvm.func @tsjs_main
// METHOD: llvm.call @tsllvm_rt_object_get
// METHOD: llvm.call @tsllvm_rt_invoke

// SYMBOL-LABEL: llvm.func @tsjs_main
// SYMBOL: llvm.call @tsllvm_rt_realm_get
// SYMBOL: llvm.call @tsllvm_rt_property_key
// SYMBOL: llvm.call @tsllvm_rt_object_define

// SCRIPT-LABEL: func.func @tsjs_main
// SCRIPT: %receiver = dyn.realm.global

// RUN: %tsllvm build %e2e/arrays/core_array_results.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ARRAY-RESULT
// ARRAY-RESULT-LABEL: llvm.func @tsjs_main
// ARRAY-RESULT: llvm.call @tsllvm_rt_object_get
// ARRAY-RESULT: llvm.call @tsllvm_rt_invoke
