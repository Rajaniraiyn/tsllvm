// RUN: if [ "$(uname -m)" = x86_64 ]; then %tsllvm build %e2e/numbers/rounding-target.js --emit=asm -O2 -o - | FileCheck %s --check-prefix=V2; fi
// RUN: if [ "$(uname -m)" = x86_64 ]; then %tsllvm build %e2e/numbers/rounding-target.js --emit=llvm-ir -O0 -C target-cpu=x86-64 -o - | FileCheck %s --check-prefix=BASELINE; fi

// V2-DAG: roundsd{{[[:space:]]+}}$9,
// V2-DAG: roundsd{{[[:space:]]+}}$10,
// V2-DAG: roundsd{{[[:space:]]+}}$11,

// BASELINE: define {{.*}} @tsjs_main(
// BASELINE-SAME: #[[ATTR:[0-9]+]]
// BASELINE: attributes #[[ATTR]] = { {{.*}}"target-cpu"="x86-64"
