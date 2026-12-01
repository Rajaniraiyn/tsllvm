// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread %e2e/heap/_interval.c %regexp-archive -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s --check-prefix=INTERVAL
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/heap/adaptive-interval.js -o "$temp/program" && TSLLVM_GC_STATS=1 "$temp/program" 2>&1 | FileCheck %s --check-prefix=JS

// INTERVAL: collection grows with live heap and resets to the 8 MiB floor
// JS: 16778240 23 42
// JS-NEXT: tsllvm gc collections={{[1-9][0-9]*}}
