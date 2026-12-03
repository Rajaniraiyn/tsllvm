// RUN: %tsllvm build %e2e/ffi/narrow.mjs --emit=dyn -o - | FileCheck %s --check-prefix=TYPES
// RUN: %tsllvm build %e2e/console/console_hello.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=PRUNE --implicit-check-not=tsllvm_rt_builtin_ffi --implicit-check-not=ffi_callback_invoke

// TYPES: dyn.ffi.open {{.*}} ["narrow8:bbB", "narrow16:SsS", "char_identity:cc"]

// PRUNE: define {{.*}} @main(
