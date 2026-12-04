// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-property-layout.ts --emit=dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: TSLLVM_HINTS=ast %tsllvm build %e2e/tooling/hinted-property-layout.ts --emit=mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// RUN: TSLLVM_HINTS=off %tsllvm build %e2e/tooling/hinted-property-layout.ts --emit=dyn -o - | FileCheck %s --check-prefix=OFF --implicit-check-not=hinted_slot

// DYN-LABEL: func.func @tsjs_main
// DYN: dyn.object.get {{.*}} {hinted_slot = 1 : i64, readonly_hint}
// DYN-LABEL: func.func @tsjs_read_
// DYN: dyn.object.get {{.*}} {hinted_slot = 1 : i64, readonly_hint}
// DYN: dyn.object.get {{.*}} {hinted_slot = 1 : i64, readonly_hint}
// DYN-LABEL: func.func @tsjs_difference_
// DYN: dyn.object.get {{.*}} {hinted_slot = 1 : i64}
// DYN: dyn.number_pair
// DYN: dyn.number_sub
// DYN: dyn.binary sub

// NATIVE-LABEL: llvm.func @tsjs_read_
// NATIVE: llvm.call @tsllvm_rt_stable_own_data_hinted
// NATIVE: llvm.icmp
// NATIVE: llvm.cond_br
// NATIVE: %[[SLOT:.*]] = llvm.mlir.constant(1 : i64) : i64
// NATIVE: llvm.call @tsllvm_rt_object_get_literal({{.*}}, %[[SLOT]])

// OFF: dyn.object.get
