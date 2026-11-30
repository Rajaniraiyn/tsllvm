// RUN: %tsllvm build %e2e/intl/normalize.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=KEEP
// RUN: %tsllvm build %e2e/console/console_hello.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=DROP --implicit-check-not=@norm_decompositions --implicit-check-not=@string_normalize

// KEEP: @norm_decompositions = internal
// KEEP: define internal {{.*}}@string_normalize(
// DROP: define {{.*}}@main(
