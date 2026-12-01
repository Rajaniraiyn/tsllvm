// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=DENSE
// RUN: { echo 'module attributes {dyn.use_jsc_encoding = true} {'; cat %s; echo '}'; } | tsllvm-opt --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=DENSE
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=GENERIC
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=native-indexed-access=false' | FileCheck %s --check-prefix=BOXED

// DENSE-LABEL: llvm.func @masked(
// DENSE: llvm.call @tsllvm_rt_object_get_i32_key({{.*}}) : (i64, i32, !llvm.ptr)
// DENSE: llvm.call @tsllvm_rt_object_set_i32_key({{.*}}) : (i64, i32, i64, i64)
// BOXED-LABEL: llvm.func @masked(
// BOXED: llvm.call @tsllvm_rt_object_get_number_key(
// BOXED: llvm.call @tsllvm_rt_object_set_number_key(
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

// The joined key has a range on its Number path, but the value fact still
// includes the exception sentinel. Keep the boxed key after the TDZ check.
// DENSE-LABEL: llvm.func @checked_key(
// DENSE: llvm.call @tsllvm_rt_check_init(
// DENSE: llvm.call @tsllvm_rt_object_get(
// DENSE: llvm.call @tsllvm_rt_object_set(
func.func @checked_key(%receiver: !dyn.value, %initialized: i1) -> !dyn.value {
  %index = dyn.number 0x3ff0000000000000
  %hole = dyn.hole
  cf.cond_br %initialized, ^check(%index : !dyn.value), ^check(%hole : !dyn.value)
^check(%raw: !dyn.value):
  %key = dyn.check_init %raw, "index"
  %failed = dyn.is_exception %key
  cf.cond_br %failed, ^throw, ^access
^access:
  %value = dyn.object.get %receiver, %key
  %result = dyn.object.set %receiver, %key, %value, 1
  return %result : !dyn.value
^throw:
  dyn.return_exception
}
