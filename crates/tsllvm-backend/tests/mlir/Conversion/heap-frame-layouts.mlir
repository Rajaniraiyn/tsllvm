// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_frame-layouts.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_frame-layouts.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: suspended spills trace boxed values and aliases only
// CHECK-NEXT: completed frames release their spills
// CHECK-NEXT: disposal owners retain their resources until they become unreachable
// CHECK-NEXT: queued async generator requests retain and charge their payloads
