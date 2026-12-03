// RUN: %tsllvm build %e2e/node/fs/promise-files/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/node/fs/promise-files/main.mjs -o "$temp/probe" && (cd "$temp" && ./probe) | FileCheck %s --check-prefix=NATIVE
// CHECK: llvm.call @tsllvm_rt_builtin_fs_promises
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK: llvm.call @tsllvm_rt_async_drain
// NATIVE: concurrent reads cafc202c32 yvwgLDI= cafc202c32 yvwgLDI= cafc202c32
