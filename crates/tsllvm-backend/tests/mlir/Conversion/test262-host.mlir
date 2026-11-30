// RUN: %tsllvm build %e2e/test262-host/detach.mjs --test262-host --emit=dyn -o - | FileCheck %s --check-prefix=HOST
// RUN: %tsllvm build %e2e/test262-host/detach.mjs --test262-host --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// RUN: %tsllvm build %e2e/test262-host/detach.mjs --emit=dyn -o - | FileCheck %s --check-prefix=NODE
//
// HOST-LABEL: func.func @mod0.eval
// HOST: dyn.realm.get "$262", 0
// HOST-LABEL: func.func @tsjs_main
// HOST: dyn.test262.install
// HOST-NEXT: func.call @mod0.init
//
// NATIVE-LABEL: llvm.func @tsjs_main
// NATIVE: llvm.call @tsllvm_rt_test262_install
//
// NODE-LABEL: func.func @tsjs_main
// NODE-NOT: dyn.test262.install
// NODE: func.call @mod0.init
