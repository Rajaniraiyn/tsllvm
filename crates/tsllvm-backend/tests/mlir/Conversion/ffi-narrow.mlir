// RUN: %tsllvm build %e2e/ffi/narrow.mjs --target=x86_64-unknown-linux-gnu --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SYSV
// RUN: %tsllvm build %e2e/ffi/narrow.mjs --target=aarch64-unknown-linux-gnu --emit=mlir-llvm --ffi-link ./libinterop.so -o - | FileCheck %s --check-prefix=AAPCS

// SYSV-LABEL: llvm.func internal @tsjs.ffi.bbB
// SYSV: llvm.call %{{[^ (]+}}({{.*}}) : !llvm.ptr, (i8 {llvm.signext}, i8 {llvm.zeroext}) -> (i8 {llvm.signext})

// AAPCS-LABEL: llvm.func internal @tsjs.ffi.linked.narrow8.bbB
// AAPCS: llvm.call @narrow8({{.*}}) : (i8, i8) -> i8
