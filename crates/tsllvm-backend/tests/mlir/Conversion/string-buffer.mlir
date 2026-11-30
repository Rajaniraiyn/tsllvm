// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm | FileCheck %s
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/strings/string-buffer-prefixes.js -o "$tmp/strings" && node %e2e/strings/string-buffer-prefixes.js > "$tmp/oracle" && TSLLVM_DISABLE_STRING_BUFFER=1 "$tmp/strings" > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native"

// CHECK-LABEL: llvm.func @first
func.func @first() -> !dyn.value {
  // CHECK: %[[CACHE1:.*]] = llvm.mlir.addressof @[[CACHE:tsjs\.literal\.raw\.[0-9]+]]
  // CHECK: %[[TEXT1:.*]] = llvm.mlir.addressof @[[TEXT:tsjs.str.[0-9]+]]
  // CHECK: llvm.call @tsllvm_rt_string_lit(%[[CACHE1]], %[[TEXT1]],
  %s = dyn.string "same"
  return %s : !dyn.value
}

// CHECK-LABEL: llvm.func @second
func.func @second() -> !dyn.value {
  // CHECK: %[[CACHE2:.*]] = llvm.mlir.addressof @[[CACHE]]
  // CHECK: %[[TEXT2:.*]] = llvm.mlir.addressof @[[TEXT]]
  // CHECK: llvm.call @tsllvm_rt_string_lit(%[[CACHE2]], %[[TEXT2]],
  %s = dyn.string "same"
  return %s : !dyn.value
}
