// RUN: work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; %tsllvm build %e2e/iterators/iterator-link-brands.js --runtime-link=bitcode -O0 -o "$work/program" && "$work/program" | FileCheck %s
// RUN: work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; %tsllvm build %e2e/iterators/iterator-link-brands.js --runtime-link=bitcode -O2 -o "$work/program" && "$work/program" | FileCheck %s

// CHECK: 42 true
// CHECK-NEXT: TypeError
// CHECK-NEXT: true
// CHECK-NEXT: true
