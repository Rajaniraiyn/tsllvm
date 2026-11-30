// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_dispatcher-roots.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_dispatcher-roots.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: queued callbacks keep arguments alive until admission
// CHECK-NEXT: finished callbacks release their payloads
