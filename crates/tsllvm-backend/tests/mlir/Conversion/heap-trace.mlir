// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_trace.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_trace.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: recycled shape slots reject stale inline cache guards
// CHECK-NEXT: temporary dynamic keys leave the shape table bounded
// CHECK-NEXT: shape transitions grow, prune and survive dictionary conversion
// CHECK-NEXT: fields, captures, and present elements
// CHECK-NEXT: mark reset and opaque coverage
