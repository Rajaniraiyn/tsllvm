// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/annotation-hints.ts --emit=dyn -o - | FileCheck %s --check-prefix=AST
// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/annotation-hints.ts --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// RUN: TSLLVM_HINTS=off %tsllvm build %e2e/tooling/annotation-hints.ts --emit=dyn -o - | FileCheck %s --check-prefix=OFF --implicit-check-not=dyn.number_pair

// AST-LABEL: func.func @tsjs_main
// AST-COUNT-2: dyn.number_pair
// AST-LABEL: func.func @tsjs_subtract_
// AST: dyn.store %arg0, {{.*}} {hint = #dyn.hint<number>}
// AST: dyn.store %arg1, {{.*}} {hint = #dyn.hint<number>}
// AST: %[[CHECK:.*]] = dyn.number_pair
// AST: cf.cond_br %[[CHECK]]
// AST: dyn.number_sub
// AST: dyn.binary sub
// AST-LABEL: func.func @tsjs_mixed_
// AST-NOT: dyn.number_pair
// AST: dyn.binary sub

// NATIVE-LABEL: llvm.func @tsjs_subtract_
// NATIVE: llvm.icmp
// NATIVE: llvm.cond_br
// NATIVE: llvm.fsub
// NATIVE: llvm.call @tsllvm_rt_binary_sub

// OFF: dyn.binary sub
