// RUN: %tsllvm build %e2e/node/process/metadata/main.mjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: if [[ "$(uname -s)" == Darwin ]]; then work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; echo 'console.log(process.execPath.endsWith("/native"), process.argv0);' > "$work/main.js" && %tsllvm build "$work/main.js" -o "$work/native" && ln -s native "$work/alias" && (cd "$work" && exec -a custom-argv0 ./alias) | FileCheck %s --check-prefix=DARWIN; fi

// DARWIN: true custom-argv0
// CHECK: llvm.call @tsllvm_rt_builtin_process
// CHECK-LABEL: llvm.func @tsjs_main
// CHECK: llvm.call @tsllvm_rt_async_install
// CHECK: llvm.call @tsllvm_rt_process_entry
// CHECK: llvm.call @tsllvm_rt_async_drain
