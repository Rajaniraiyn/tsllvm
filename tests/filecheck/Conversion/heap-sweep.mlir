// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_sweep.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_sweep.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" --stress | FileCheck %s

// CHECK: free slot reused; large span released
// CHECK-NEXT: allocation loop stays bounded
// CHECK-NEXT: opaque allocations prevent sweep
