// RUN: %tsllvm build %e2e/modules/builtin-live-exports/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=LINK
// RUN: %tsllvm build %e2e/modules/builtin-live-exports/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI

// LINK-LABEL: func.func @mod0.eval
// LINK: dyn.builtin.get 0, 1
// LINK: dyn.builtin.get 1, 1
// LINK: dyn.invoke
// LINK-LABEL: func.func @mod0.load
// LINK: dyn.builtin.link 0
// LINK: dyn.builtin.link 1
// LINK: func.call @mod{{[0-9]+}}.import
// ABI-LABEL: llvm.func @mod0.eval
// ABI: llvm.call @tsllvm_rt_builtin_console
// ABI: llvm.call @tsllvm_rt_builtin_module


// RUN: %tsllvm build %e2e/modules/builtin-late-link/main.cjs --emit=dyn -o - | FileCheck %s --check-prefix=LATE
// LATE: %[[INITIALIZED:[a-z0-9]+]] = dyn.builtin.link 0
// LATE-NEXT: {{.*}}dyn.async.import_builtin @mod{{[0-9]+}}.namespace.get, %[[INITIALIZED]]
