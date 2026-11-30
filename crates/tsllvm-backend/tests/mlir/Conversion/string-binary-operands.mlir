// RUN: tsllvm-opt %s --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=STRING
// RUN: { echo 'module attributes {dyn.use_jsc_encoding = true} {'; cat %s; echo '}'; } | tsllvm-opt --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=STRING
// RUN: tsllvm-opt %s --mem2reg '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=GENERIC

// STRING-LABEL: llvm.func @one_string(
// STRING: llvm.call @tsllvm_rt_binary_add_string(
// STRING: llvm.call @tsllvm_rt_binary_lt_string(
// STRING: llvm.call @tsllvm_rt_binary_ge_string(
// GENERIC-LABEL: llvm.func @one_string(
// GENERIC: llvm.call @tsllvm_rt_binary_add(
// GENERIC: llvm.call @tsllvm_rt_binary_lt(
// GENERIC: llvm.call @tsllvm_rt_binary_ge(
func.func @one_string(%input: !dyn.value) -> !dyn.value {
  %slot = dyn.local
  %prefix = dyn.string "pré"
  dyn.store %prefix, %slot
  %left = dyn.load %slot
  %joined = dyn.binary add %left, %input
  %lt = dyn.binary lt %joined, %left
  %ge = dyn.binary ge %left, %lt
  return %ge : !dyn.value
}

// STRING-LABEL: llvm.func @unknown(
// STRING: llvm.call @tsllvm_rt_binary_add(
// STRING: llvm.call @tsllvm_rt_binary_lt(
func.func @unknown(%first: !dyn.value, %second: !dyn.value) -> !dyn.value {
  %sum = dyn.binary add %first, %second
  %order = dyn.binary lt %sum, %second
  return %order : !dyn.value
}
