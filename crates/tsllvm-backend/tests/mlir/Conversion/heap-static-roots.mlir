// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=0 %e2e/heap/_static-roots.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread -DTSV_USE_JSC=1 %e2e/heap/_static-roots.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s

// CHECK: realm, symbol registry, and built-in module identities survive
// CHECK-NEXT: native modules retain CommonJS origins and warning prototypes

// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && for encoding in nanbox jsc; do %tsllvm build %e2e/heap/cjs-cache-after-checkpoint/main.cjs -C value-encoding="$encoding" -o "$temp/program" && TSLLVM_GC_STRESS=1 TSLLVM_GC_STATS=1 "$temp/program" 2>&1 | FileCheck %s --check-prefix=CACHE || exit $?; done

// CACHE: true true retained
// CACHE-NEXT: tsllvm gc collections={{[1-9][0-9]*}}
