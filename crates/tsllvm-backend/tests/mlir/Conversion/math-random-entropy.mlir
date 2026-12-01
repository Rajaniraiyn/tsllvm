// RUN: if [ "$(uname -s)" = Linux ]; then %tsllvm build %e2e/numbers/math_random_entropy.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=ENTROPY; fi

// ENTROPY: call {{.*}}@getrandom(
