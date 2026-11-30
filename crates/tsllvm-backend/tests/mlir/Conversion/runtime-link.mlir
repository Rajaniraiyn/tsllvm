// RUN: work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; %tsllvm build %e2e/tooling/runtime-link.js -O2 --runtime-link=bitcode -v -o "$work/program" 2>&1 | FileCheck %s --check-prefix=BITCODE && "$work/program" | FileCheck %s --check-prefix=OUTPUT
// BITCODE: tsllvm: link runtime bitcode
// RUN: if [ "$(uname -s)" = Linux ]; then work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; env -u TSLLVM_CC %tsllvm build %e2e/tooling/runtime-link.js -O2 --runtime-link=precompiled -v -o "$work/program" 2>&1 | FileCheck %s && "$work/program" | FileCheck %s --check-prefix=OUTPUT; fi
// CHECK: tsllvm: {{[1-9][0-9]*}} runtime definitions for inlining
// CHECK: runtime.o
// OUTPUT: second undefined
