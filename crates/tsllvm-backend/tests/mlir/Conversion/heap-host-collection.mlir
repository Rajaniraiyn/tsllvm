// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_host-collection.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_host-collection.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: a held target clears after the host checkpoint
// CHECK-NEXT: stress collection reclaims backing buffers between host turns
// CHECK-NEXT: entry polls preserve published boxed values and raw aliases
