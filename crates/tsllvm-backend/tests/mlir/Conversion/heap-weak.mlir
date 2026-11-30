// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_weak.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_weak.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: parked iterator record detached before sweep
// CHECK-NEXT: ephemeron fixed point, weak entries, and retired cursor
// CHECK-NEXT: kept target expires at the host checkpoint
// CHECK-NEXT: RegExp retains both its pattern and escaped source
