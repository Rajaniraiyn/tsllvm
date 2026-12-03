// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm="stable-own-data=false" | FileCheck %s --check-prefix=GENERIC --implicit-check-not=tsllvm_rt_stable_own_data
// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm="force-intrinsic-miss=true" | FileCheck %s --check-prefix=GENERIC --implicit-check-not=tsllvm_rt_stable_own_data
// RUN: %tsllvm build %e2e/objects/integrity-projections.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SOURCE
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; node %e2e/objects/integrity-projections.js > "$tmp/oracle" && for encoding in nanbox jsc; do %tsllvm build %e2e/objects/integrity-projections.js -C "value-encoding=$encoding" -C stable-own-data=off -o "$tmp/off" && "$tmp/off" > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native" && %tsllvm build %e2e/objects/integrity-projections.js -C "value-encoding=$encoding" --pipeline='builtin.module(canonicalize,tsllvm-split-suspensions,mem2reg,canonicalize,cse,tsllvm-lower-to-llvm{force-intrinsic-miss=true})' -o "$tmp/miss" && "$tmp/miss" > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native" || exit 1; done

// SOURCE-LABEL: llvm.func @{{.*}}readAround
// SOURCE: llvm.call @tsllvm_rt_stable_own_data
// SOURCE: llvm.call @tsllvm_rt_object_get
//
// CHECK-LABEL: llvm.func @repeated_reads(
// CHECK: %[[VALUE:.*]] = llvm.call @tsllvm_rt_stable_own_data
// CHECK: %[[VALID:.*]] = llvm.icmp "ne" %[[VALUE]],
// CHECK: llvm.cond_br %[[VALID]], ^{{[^ (]+}}(%[[VALUE]] : i64),
// CHECK: llvm.call @tsllvm_rt_object_get
// CHECK: llvm.call @tsllvm_rt_call
// CHECK-NOT: llvm.call @tsllvm_rt_stable_own_data
// CHECK: llvm.cond_br %[[VALID]], ^{{[^ (]+}}(%[[VALUE]] : i64),
// CHECK: llvm.call @tsllvm_rt_object_get
//
// GENERIC-LABEL: llvm.func @repeated_reads(
// GENERIC: llvm.call @tsllvm_rt_object_get
// GENERIC: llvm.call @tsllvm_rt_call
// GENERIC: llvm.call @tsllvm_rt_object_get
func.func @repeated_reads(%receiver: !dyn.value, %callback: !dyn.value) -> !dyn.value {
  %key = dyn.string "x"
  %before = dyn.object.get %receiver, %key
  %change = dyn.call %callback(%receiver)
  %after = dyn.object.get %receiver, %key
  return %after : !dyn.value
}

// CHECK-LABEL: llvm.func @different_keys(
// CHECK-NOT: llvm.call @tsllvm_rt_stable_own_data
// CHECK: llvm.call @tsllvm_rt_object_get
// CHECK-NOT: llvm.call @tsllvm_rt_stable_own_data
// CHECK: llvm.call @tsllvm_rt_object_get
func.func @different_keys(%receiver: !dyn.value) -> !dyn.value {
  %x = dyn.string "x"
  %y = dyn.string "y"
  %first = dyn.object.get %receiver, %x
  %second = dyn.object.get %receiver, %y
  return %second : !dyn.value
}
