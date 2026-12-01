// RUN: %tsllvm build %e2e/tooling/size-defaults.js -Oz --emit=llvm-ir --print=passes -o - 2>&1 >/dev/null | FileCheck %s --check-prefix=MERGE
// RUN: if [ "$(uname -m)" = x86_64 ]; then %tsllvm build %e2e/tooling/size-defaults.js -Oz --emit=asm -Xllvm -debug-pass=Structure -o - 2>&1 >/dev/null | FileCheck %s --check-prefix=OUTLINE; fi
// RUN: if [ "$(uname -s)" = Linux ]; then tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/tooling/size-defaults.js -Oz -o "$tmp/default" && %tsllvm build %e2e/tooling/size-defaults.js -Oz -g -o "$tmp/debug" && readelf -SW "$tmp/default" | FileCheck %s --check-prefix=STRIPPED --implicit-check-not=.debug_info && readelf -SW "$tmp/debug" | FileCheck %s --check-prefix=DEBUG && node %e2e/tooling/size-defaults.js > "$tmp/oracle" && "$tmp/default" > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native" && "$tmp/debug" > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native"; fi

// MERGE: LLVM pipeline: {{.*}}mergefunc
// OUTLINE: Machine Outliner
// STRIPPED: .symtab
// DEBUG: .debug_info
