// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=DENSE
// RUN: { echo 'module attributes {dyn.use_jsc_encoding = true} {'; cat %s; echo '}'; } | tsllvm-opt --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=DENSE
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=GENERIC

// DENSE-LABEL: llvm.func @masked(
// DENSE: llvm.call @tsllvm_rt_object_get_number_key(
// DENSE: llvm.call @tsllvm_rt_object_set_number_key(
// GENERIC-LABEL: llvm.func @masked(
// GENERIC: llvm.call @tsllvm_rt_object_get(
// GENERIC: llvm.call @tsllvm_rt_object_set(
func.func @masked(%receiver: !dyn.value) -> !dyn.value {
  %a = dyn.number 0x401C000000000000
  %b = dyn.number 0x4008000000000000
  %index = dyn.binary bitand %a, %b
  %value = dyn.object.get %receiver, %index
  %result = dyn.object.set %receiver, %index, %value, 1
  return %result : !dyn.value
}

// DENSE-LABEL: llvm.func @unknown(
// DENSE: llvm.call @tsllvm_rt_object_get(
func.func @unknown(%receiver: !dyn.value, %key: !dyn.value) -> !dyn.value {
  %value = dyn.object.get %receiver, %key
  return %value : !dyn.value
}
