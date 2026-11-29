// RUN: target/ci/tsllvm emit-mlir tests/e2e/test262_raw.js | tsllvm-opt --tsllvm-lower-to-llvm | FileCheck %s

// CHECK-LABEL: llvm.func @tsjs_main()
// CHECK: llvm.call @tsllvm_rt_print_end()
// CHECK: llvm.call @tsllvm_rt_throw_error
// CHECK-NEXT: llvm.unreachable
