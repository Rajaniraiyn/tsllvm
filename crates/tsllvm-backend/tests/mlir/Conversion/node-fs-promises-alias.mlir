// RUN: %tsllvm build %e2e/node-fs-promises-alias/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/node-fs-promises-alias/main.mjs --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=LINK
// CHECK-LABEL: llvm.func @mod0.eval
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_fs
// CHECK-DAG: llvm.call @tsllvm_rt_builtin_module
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK-NOT: llvm.call @tsllvm_rt_async_install
// CHECK: llvm.return

// LINK-LABEL: define {{.*}}i32 @main(
// LINK: load ptr, ptr @dynamic_dispatcher
