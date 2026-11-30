// RUN: TSLLVM_HINTS=on %tsllvm build %e2e/tooling/type-hints.js --emit=dyn -o - | FileCheck %s --check-prefix=HINTS
// RUN: TSLLVM_HINTS=on %tsllvm build %e2e/tooling/type-hints-ts.ts --emit=dyn -o - | FileCheck %s --check-prefix=TYPES
// RUN: TSLLVM_HINTS=off %tsllvm build %e2e/tooling/type-hints.js --emit=dyn -o - | FileCheck %s --check-prefix=OFF --implicit-check-not='#dyn.hint' --implicit-check-not=dyn.number_pair
// RUN: TSLLVM_HINTS=on %tsllvm build %e2e/tooling/type-hints.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=FAST --implicit-check-not='#dyn.hint'
// RUN: TSLLVM_HINTS=lie %tsllvm build %e2e/tooling/type-hints.js --emit=mlir-llvm -o - -C value-encoding=jsc | FileCheck %s --check-prefixes=FAST,JSC --implicit-check-not='#dyn.hint'

// HINTS-LABEL: func.func @tsjs_main
// HINTS: func.call
// HINTS: dyn.type_hint {{.*}} {hint = #dyn.hint<number>}
// HINTS: dyn.store %arg0, {{.*}} {hint = #dyn.hint<number>}
// HINTS: dyn.store %arg1, {{.*}} {hint = #dyn.hint<number>}
// HINTS: dyn.type_hint {{.*}} {hint = #dyn.hint<number>}
// HINTS: %[[NUMBERS:.*]] = dyn.number_pair
// HINTS: cf.cond_br %[[NUMBERS]]
// HINTS: dyn.number_sub
// HINTS: dyn.binary sub
// HINTS-LABEL: func.func @tsjs_subtractStrings_
// HINTS: dyn.type_hint {{.*}} {hint = #dyn.hint<string>}
// HINTS: dyn.binary sub {{[^{}]*$}}

// TYPES-LABEL: func.func @tsjs_main
// TYPES: dyn.type_hint {{.*}} {hint = #dyn.hint<function>}
// TYPES: dyn.type_hint {{.*}} {hint = #dyn.hint<int_like>}
// TYPES: dyn.invoke
// TYPES: dyn.type_hint {{.*}} {hint = #dyn.hint<number>}
// TYPES: dyn.type_hint {{.*}} {hint = #dyn.hint<string>}
// TYPES: dyn.type_hint {{.*}} {hint = #dyn.hint<boolean>}
// TYPES-LABEL: func.func @tsjs_difference_
// TYPES: %[[NUMBERS:.*]] = dyn.number_pair
// TYPES: cf.cond_br %[[NUMBERS]]
// TYPES: dyn.number_sub
// TYPES: dyn.binary sub

// OFF: dyn.binary sub

// FAST: llvm.icmp
// FAST: llvm.icmp
// FAST: llvm.and
// FAST: llvm.cond_br
// JSC: llvm.sub {{.*}} : i64
// JSC: llvm.sub {{.*}} : i64
// FAST: llvm.fsub
// FAST: llvm.fcmp "uno"
// FAST: llvm.select
// JSC: llvm.add {{.*}} : i64
// FAST: llvm.br ^[[JOIN:bb[0-9]+]](
// FAST: %[[GENERIC:[0-9]+]] = llvm.call @tsllvm_rt_binary_sub
// FAST: llvm.cond_br {{.*}}, ^{{bb[0-9]+}}, ^[[JOIN]](%[[GENERIC]] : i64)
