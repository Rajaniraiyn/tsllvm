// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=WIDE
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=wide-bitwise=false' | FileCheck %s --check-prefix=GENERIC

// WIDE-LABEL: llvm.func @bitwise(
// WIDE: llvm.call @tsllvm_rt_binary_bitand_wide(
// WIDE: llvm.call @tsllvm_rt_binary_bitor_wide(
// WIDE: llvm.call @tsllvm_rt_binary_bitxor_wide(
// WIDE: llvm.call @tsllvm_rt_binary_shl_wide(
// WIDE: llvm.call @tsllvm_rt_binary_sar_wide(
// WIDE: llvm.call @tsllvm_rt_binary_shr_wide(
// GENERIC-LABEL: llvm.func @bitwise(
// GENERIC: llvm.call @tsllvm_rt_binary_bitand(
// GENERIC: llvm.call @tsllvm_rt_binary_bitor(
// GENERIC: llvm.call @tsllvm_rt_binary_bitxor(
// GENERIC: llvm.call @tsllvm_rt_binary_shl(
// GENERIC: llvm.call @tsllvm_rt_binary_sar(
// GENERIC: llvm.call @tsllvm_rt_binary_shr(
func.func @bitwise(%a: !dyn.value, %b: !dyn.value) -> !dyn.value {
  %and = dyn.binary bitand %a, %b
  %or = dyn.binary bitor %and, %a
  %xor = dyn.binary bitxor %or, %a
  %shl = dyn.binary shl %xor, %b
  %sar = dyn.binary sar %shl, %b
  %shr = dyn.binary shr %sar, %b
  return %shr : !dyn.value
}
