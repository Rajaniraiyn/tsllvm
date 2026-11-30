// RUN: tsllvm-opt %s --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefixes=TYPED,NANBOX
// RUN: { echo 'module attributes {dyn.use_jsc_encoding = true} {'; cat %s; echo '}'; } | tsllvm-opt --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefixes=TYPED,JSC
// RUN: tsllvm-opt %s --mem2reg '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=BOXED

// TYPED-LABEL: llvm.func @select(
// TYPED: %[[INITIAL:.*]] = llvm.call @tsllvm_rt_string_ref_lit
// TYPED: %[[NEXT:.*]] = llvm.call @tsllvm_rt_string_ref_lit
// TYPED-NOT: llvm.ptrtoint
// TYPED: llvm.br ^[[HEADER:bb[0-9]+]](%[[INITIAL]] : !llvm.ptr)
// TYPED: ^[[HEADER]](%[[STRING:[^:]+]]: !llvm.ptr):
// TYPED-NOT: llvm.inttoptr
// TYPED-NOT: llvm.ptrtoint
// TYPED: llvm.call @tsllvm_rt_string_ref_truthy(%[[STRING]])
// TYPED: llvm.call @tsllvm_rt_string_ref_equal(%[[STRING]], %[[NEXT]])
// TYPED-NOT: llvm.ptrtoint
// TYPED: llvm.br ^[[HEADER]](%[[NEXT]] : !llvm.ptr)
// TYPED: %[[BITS:.*]] = llvm.ptrtoint %[[STRING]]
// NANBOX: llvm.or %[[BITS]],
// JSC: llvm.return %[[BITS]] : i64
// BOXED-LABEL: llvm.func @select(
// BOXED: llvm.call @tsllvm_rt_string_lit
// BOXED: llvm.call @tsllvm_rt_truthy
// BOXED: llvm.call @tsllvm_rt_binary_seq
func.func @select(%repeat: i1) -> !dyn.value {
  %slot = dyn.local
  %initial = dyn.string "start"
  %next = dyn.string "end"
  dyn.store %initial, %slot
  cf.br ^head
^head:
  %value = dyn.load %slot
  %truthy = dyn.truthy %value
  %same_value = dyn.binary seq %value, %next
  %same = dyn.truthy %same_value
  %different = arith.xori %truthy, %same : i1
  %again = arith.andi %different, %repeat : i1
  cf.cond_br %again, ^body, ^done
^body:
  dyn.store %next, %slot
  cf.br ^head
^done:
  return %value : !dyn.value
}
