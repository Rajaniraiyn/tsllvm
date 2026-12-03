// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_host-collection.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_host-collection.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: a held target clears after the host checkpoint
// CHECK-NEXT: stress collection reclaims backing buffers between host turns
// CHECK-NEXT: entry polls preserve published boxed values and raw aliases

// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && for encoding in nanbox jsc; do %tsllvm build %e2e/heap/disposal-across-checkpoint.js -C value-encoding="$encoding" -o "$temp/program" && TSLLVM_GC_STRESS=1 TSLLVM_GC_STATS=1 "$temp/program" 2>&1 | FileCheck %s --check-prefix=DISPOSAL || exit $?; done

// DISPOSAL: resumed
// DISPOSAL-NEXT: stack
// DISPOSAL-NEXT: using
// DISPOSAL-NEXT: tsllvm gc collections={{[1-9][0-9]*}}
