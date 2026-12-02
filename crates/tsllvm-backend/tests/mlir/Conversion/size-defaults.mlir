// RUN: %tsllvm build %e2e/tooling/size-defaults.js -Oz --emit=llvm-ir --print=passes -o - 2>&1 >/dev/null | FileCheck %s --check-prefix=MERGE
// RUN: [ "$(uname -m)" = x86_64 ] || exit 77; %tsllvm build %e2e/tooling/size-defaults.js -Oz --emit=asm -Xllvm -debug-pass=Structure -o - 2>&1 >/dev/null | FileCheck %s --check-prefix=OUTLINE
// RUN: [ "$(uname -s)" = Linux ] || exit 77; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/tooling/size-defaults.js -Oz -o "$tmp/default" && %tsllvm build %e2e/tooling/size-defaults.js -Oz -g -o "$tmp/debug" && readelf -SW "$tmp/default" | FileCheck %s --check-prefix=STRIPPED --implicit-check-not=.debug_info && readelf -SW "$tmp/debug" | FileCheck %s --check-prefix=DEBUG && node %e2e/tooling/size-defaults.js > "$tmp/oracle" && "$tmp/default" > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native" && "$tmp/debug" > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native"

// MERGE: LLVM pipeline: {{.*}}mergefunc
// OUTLINE: Machine Outliner
// STRIPPED: .symtab
// DEBUG: .debug_info
