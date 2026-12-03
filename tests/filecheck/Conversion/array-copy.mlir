// RUN: %tsllvm build %e2e/arrays/change-by-copy.js --emit=dyn -o - | FileCheck %s
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/arrays/change-by-copy.js --pipeline='builtin.module(tsllvm-lower-to-llvm{guard-array-methods=false})' -o "$tmp/copy" && "$tmp/copy" > "$tmp/native" && node %e2e/arrays/change-by-copy.js > "$tmp/oracle" && cmp "$tmp/oracle" "$tmp/native"

// CHECK-DAG: dyn.array.invoke {{.*}} "source.toReversed"
// CHECK-DAG: dyn.array.invoke {{.*}} "source.toSorted"
// CHECK-DAG: dyn.array.invoke {{.*}} "source.toSpliced"
// CHECK-DAG: dyn.array.invoke {{.*}} "source.with"
