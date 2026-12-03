// RUN: [ "$(uname -s)" = Linux ] && [[ $(uname -m) = x86_64 || $(uname -m) = aarch64 ]] || exit 77; temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O2 -pthread -DTSV_USE_JSC=0 %e2e/heap/_native-roots.c runtime/heap/tsllvm_heap_native_roots.c -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: [ "$(uname -s)" = Linux ] && [[ $(uname -m) = x86_64 || $(uname -m) = aarch64 ]] || exit 77; temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O2 -pthread -fno-omit-frame-pointer -DTSV_USE_JSC=1 %e2e/heap/_native-roots.c runtime/heap/tsllvm_heap_native_roots.c -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: span membership
// CHECK-NEXT: explicit boxed, raw, and exception roots
// CHECK-NEXT: stack and saved register roots
