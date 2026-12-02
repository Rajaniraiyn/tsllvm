// RUN: [ "$(uname -s)" = Linux ] || exit 77; %tsllvm build %e2e/numbers/math_random_entropy.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=ENTROPY

// ENTROPY: call {{.*}}@getrandom(
