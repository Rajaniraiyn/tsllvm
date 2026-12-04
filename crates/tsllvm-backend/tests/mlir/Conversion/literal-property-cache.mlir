// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=CACHE
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm=value-encoding=jsc | FileCheck %s --check-prefix=CACHE
// RUN: tsllvm-opt %s '--tsllvm-lower-to-llvm=literal-property-cache=false' | FileCheck %s --check-prefix=GENERIC

// CACHE: llvm.mlir.global private @[[READ:tsjs.cache.[0-9]+]]() {{.*}} : !llvm.array<8 x i64>
// CACHE-LABEL: llvm.func @read_write(
// CACHE: %[[STRING:.*]] = llvm.mlir.addressof @[[ATOM:tsjs.literal.raw.[0-9]+]]
// CACHE: llvm.call @tsllvm_rt_string_lit(%[[STRING]],
// CACHE: %[[USE:.*]] = llvm.mlir.addressof @[[READ]]
// CACHE: %[[KEY:.*]] = llvm.mlir.addressof @[[ATOM]]
// CACHE: %[[NOHINT:.*]] = llvm.mlir.constant(-1 : i64) : i64
// CACHE: llvm.call @tsllvm_rt_object_get_literal({{.*}}, %[[USE]], %[[KEY]], %[[NOHINT]])
// CACHE: %[[DEF:.*]] = llvm.mlir.addressof @tsjs.cache.
// CACHE: llvm.call @tsllvm_rt_object_set_literal({{.*}}, %[[DEF]])
// GENERIC-LABEL: llvm.func @read_write(
// GENERIC: llvm.call @tsllvm_rt_object_get(
// GENERIC: llvm.call @tsllvm_rt_object_set(
func.func @read_write(%receiver: !dyn.value, %data: !dyn.value) -> !dyn.value {
  %key = dyn.string "value"
  %old = dyn.object.get %receiver, %key
  %written = dyn.object.set %receiver, %key, %data, 1
  return %old : !dyn.value
}

// CACHE-LABEL: llvm.func @computed(
// CACHE: llvm.call @tsllvm_rt_object_get(
func.func @computed(%receiver: !dyn.value, %key: !dyn.value) -> !dyn.value {
  %value = dyn.object.get %receiver, %key
  return %value : !dyn.value
}
