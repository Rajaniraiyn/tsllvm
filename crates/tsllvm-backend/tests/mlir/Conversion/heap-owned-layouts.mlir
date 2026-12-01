// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -shared -fPIC %e2e/ffi/interop.c -o "$temp/libinterop.so" && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_owned-layouts.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" "$temp/libinterop.so" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -shared -fPIC %e2e/ffi/interop.c -o "$temp/libinterop.so" && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_owned-layouts.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" "$temp/libinterop.so" | FileCheck %s

// CHECK: dictionary and view retain their owned backing
// CHECK-NEXT: transfer leaves one backing owner and releases the source
// CHECK-NEXT: sweep preserves borrowed buffer storage
// CHECK-NEXT: live libraries retain their native handle and sweep closes dead ones

// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -shared -fPIC %e2e/ffi/interop.c -o "$temp/libinterop.so" && %tsllvm build %e2e/ffi/heap-lifetime.mjs -o "$temp/program" && (cd "$temp" && TSLLVM_GC_STATS=1 TSLLVM_GC_STRESS=1 ./program) 2>&1 | FileCheck %s --check-prefix=FFI

// FFI: 41
// FFI-NEXT: 42
// FFI: tsllvm gc collections={{[1-9][0-9]*}}
