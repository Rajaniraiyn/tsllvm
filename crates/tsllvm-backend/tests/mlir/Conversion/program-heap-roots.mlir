// RUN: %tsllvm build %e2e/heap/program-roots.js --emit=mlir-llvm -O0 -o - | FileCheck %s --check-prefix=STORAGE
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_program-roots.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_program-roots.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// STORAGE-DAG: llvm.mlir.global private @tsjs.literal.raw.
// STORAGE-DAG: llvm.mlir.global private @tsjs.literal.boxed.
// STORAGE-DAG: llvm.mlir.global internal @tsjs.g.{{.*}}saved
// CHECK: module bindings and raw literal caches survive collection
// CHECK-NEXT: cleared program roots release their objects
