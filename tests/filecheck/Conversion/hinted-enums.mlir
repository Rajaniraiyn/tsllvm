// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-enums.ts --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-enums.ts --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// RUN: TSLLVM_HINTS=lie:enum %tsllvm build %e2e/tooling/hinted-enums.ts --emit=dyn -o - | FileCheck %s --check-prefix=LIE-ENUM
// RUN: ( ! %tsllvm build "$(dirname %s)/Inputs/runtime-enum.ts" --emit=dyn -o - 2>&1 ) | FileCheck %s --check-prefix=REJECT

// DYN-LABEL: func.func @tsjs_distance_
// DYN: dyn.store %arg0, {{.*}} {hint = #dyn.hint<number>}
// DYN: dyn.store %arg1, {{.*}} {hint = #dyn.hint<number>}
// DYN: dyn.number_pair
// DYN: dyn.number_sub
// DYN: dyn.binary sub

// DYN-LABEL: func.func @tsjs_label_
// DYN-NOT: dyn.number_pair
// DYN: dyn.type_hint {{.*}} {hint = #dyn.hint<string>}
// DYN: dyn.binary sub

// The enum lie predicts the other category at every enum-typed site.
// LIE-ENUM-LABEL: func.func @tsjs_distance_
// LIE-ENUM-NOT: #dyn.hint<number>
// LIE-ENUM: #dyn.hint<string>
// LIE-ENUM-NOT: dyn.number_pair
// LIE-ENUM-LABEL: func.func @tsjs_label_
// LIE-ENUM-NOT: #dyn.hint<string>
// LIE-ENUM: #dyn.hint<number>

// NATIVE-LABEL: llvm.func @tsjs_distance_
// NATIVE: llvm.icmp
// NATIVE: llvm.cond_br
// NATIVE: llvm.fsub
// NATIVE: llvm.call @tsllvm_rt_binary_sub

// REJECT: not supported yet: TypeScript runtime enum declarations
