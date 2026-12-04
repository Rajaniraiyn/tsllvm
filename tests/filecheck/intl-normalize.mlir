// RUN: %tsllvm build %e2e/intl/normalize.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=KEEP
// RUN: %tsllvm build %e2e/console/console_hello.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=DROP --implicit-check-not=@norm_decompositions --implicit-check-not=@string_normalize
// The left operand of `in` is the key. A literal key other than normalize cannot expose the method.
// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && echo 'console.log("x" in {})' > "$tmp/in.js" && %tsllvm build "$tmp/in.js" --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=DROP --implicit-check-not=@norm_decompositions --implicit-check-not=@string_normalize

// KEEP: @norm_decompositions = internal
// KEEP: define internal {{.*}}@string_normalize(
// DROP: define {{.*}}@main(
