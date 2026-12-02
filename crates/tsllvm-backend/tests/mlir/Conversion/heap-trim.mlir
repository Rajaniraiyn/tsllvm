// RUN: [ "$(uname -s)" = Linux ] && getconf GNU_LIBC_VERSION >/dev/null 2>&1 || exit 77; temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && cc -O1 -pthread %e2e/heap/_trim.c %regexp-archive -Wl,--wrap=malloc_trim -lm -o "$temp/probe" && "$temp/probe" | FileCheck %s --check-prefix=TRIM
// RUN: temp=$(mktemp -d) && trap 'rm -rf "$temp"' EXIT && %tsllvm build %e2e/heap/reclaim-dead-pages.js -o "$temp/program" && TSLLVM_GC_STRESS=1 "$temp/program" | FileCheck %s --check-prefix=JS

// TRIM: heap trim follows span reclamation
// JS: 4096 6149242
