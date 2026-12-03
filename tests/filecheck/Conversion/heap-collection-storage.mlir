// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_collection-storage.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_collection-storage.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: table allocations trigger collection and live storage sets its budget
// CHECK-NEXT: unreachable tables release their arena slots
