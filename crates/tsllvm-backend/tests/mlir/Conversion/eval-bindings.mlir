// RUN: %tsllvm emit-mlir %e2e/eval/hoisting.js | FileCheck %s --check-prefix=FRONTEND
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=LOWER

// FRONTEND-LABEL: func.func @tsjs_make_
// FRONTEND: %[[HOLE:[0-9a-z]+]] = dyn.hole
// FRONTEND-NEXT: %[[SLOT:[0-9a-z]+]] = dyn.cell %[[HOLE]]
// FRONTEND: func.call @[[EVAL:tsjs_eval\.[0-9]+\.tsjs_main]](%[[SLOT]]) : (!dyn.ref)
// FRONTEND: dyn.binding.present
// FRONTEND: dyn.realm.get "hoisted", 1
// FRONTEND: func.func @[[EVAL]](%eval_slot0: !dyn.ref)
// FRONTEND: %[[INCOMING:[0-9a-z]+]] = dyn.load %eval_slot0
// FRONTEND-NEXT: %[[PRESENT:[0-9a-z]+]] = dyn.binding.present %[[INCOMING]]
// FRONTEND-NEXT: cf.cond_br %[[PRESENT]],
// FRONTEND: %[[UNDEFINED:[0-9a-z]+]] = dyn.undefined
// FRONTEND-NEXT: dyn.store %[[UNDEFINED]], %eval_slot0
// FRONTEND: dyn.closure @[[READ:tsjs_eval\.[0-9]+\.tsjs_closure\.1]].entry, "", "() => shared", 0, false (%eval_slot0, %eval_slot1) : (!dyn.ref, !dyn.ref)
// FRONTEND: func.func @[[READ]](
// FRONTEND: dyn.binding.present
// FRONTEND: dyn.check_init {{.*}}, "shared"

// LOWER-LABEL: llvm.func @binding_present
// LOWER: llvm.icmp "ne"
// LOWER-NEXT: llvm.return
func.func @binding_present(%value: !dyn.value) -> i1 {
  %present = dyn.binding.present %value
  return %present : i1
}
