// RUN: tsllvm-opt %s --tsllvm-localize-entry-slots --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=PROMOTED --implicit-check-not=tsjs.g.counter
// RUN: tsllvm-opt %s --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=GLOBAL
// RUN: %tsllvm build %e2e/bindings/entry-slots.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SOURCE --implicit-check-not=tsjs.g.g_privateTotal_

// PROMOTED: llvm.mlir.global internal @tsjs.g.shared
// PROMOTED-LABEL: llvm.func @tsjs_main(
// PROMOTED-NOT: llvm.call @tsllvm_rt_check_init
// PROMOTED: llvm.fadd
// PROMOTED-NOT: llvm.call @tsllvm_rt_check_init
// PROMOTED: llvm.mlir.addressof @tsjs.g.shared
// PROMOTED: llvm.return

// GLOBAL: llvm.mlir.global internal @tsjs.g.counter
// GLOBAL-LABEL: llvm.func @tsjs_main(
// GLOBAL: llvm.call @tsllvm_rt_check_init
// GLOBAL: llvm.call @tsllvm_rt_binary_add

// SOURCE: llvm.mlir.global internal @tsjs.g.g_sharedTotal_
// SOURCE-LABEL: llvm.func @tsjs_main(
// SOURCE: llvm.call @tsllvm_rt_check_init

dyn.global @counter {lexical}
dyn.global @shared {lexical}

func.func private @observe() -> !dyn.value {
  %ref = dyn.global_ref @shared
  %value = dyn.load %ref
  return %value : !dyn.value
}

func.func @tsjs_main() {
  %initial = dyn.number 0.0
  %ref = dyn.global_ref @counter
  dyn.store %initial, %ref
  cf.br ^loop
^loop:
  %read = dyn.global_ref @counter
  %raw = dyn.load %read
  %value = dyn.check_init %raw, "counter"
  %failed = dyn.is_exception %value
  cf.cond_br %failed, ^error, ^increment
^increment:
  %one = dyn.number 1.0
  %next = dyn.binary add %value, %one
  dyn.store %next, %read
  %again = func.call @keep_going() : () -> i1
  cf.cond_br %again, ^loop, ^exit
^exit:
  %shared = dyn.global_ref @shared
  dyn.store %next, %shared
  return
^error:
  dyn.report_exception
}

func.func private @keep_going() -> i1
