// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O2 -pthread -DTSV_USE_JSC=0 %e2e/heap/_native-roots.c -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O2 -pthread -fno-omit-frame-pointer -DTSV_USE_JSC=1 %e2e/heap/_native-roots.c -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: span membership
// CHECK-NEXT: explicit boxed, raw, and exception roots
// CHECK-NEXT: stack and saved register roots
