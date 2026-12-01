// RUN: %tsllvm build %e2e/objects/private-field-link.js -O2 --emit=llvm-ir -o - | FileCheck %s --implicit-check-not=tsllvm_regexp_compile_linked
// RUN: %tsllvm build %e2e/objects/private-field-link.js -O0 --emit=llvm-ir -o - | FileCheck %s --implicit-check-not=tsllvm_regexp_compile_linked

// CHECK: define {{.*}}@main(
