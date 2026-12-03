// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_promise-layouts.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_promise-layouts.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: parked, ready and active reactions retain the result and spills
// CHECK-NEXT: reaction bytes are counted once until delivery retires them
// CHECK-NEXT: an unreachable pending cycle releases its reaction
// CHECK-NEXT: module roots retain a pending body through delivery

// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/heap/promise-layouts.js -o "$temp/program" && TSLLVM_GC_STRESS=1 "$temp/program" | FileCheck %s --check-prefix=ORDER

// ORDER: first
// ORDER-NEXT: second
// ORDER-NEXT: late
// ORDER-NEXT: awaited 6
