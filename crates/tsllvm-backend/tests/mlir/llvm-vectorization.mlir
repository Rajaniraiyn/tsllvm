// RUN: %tsllvm build %e2e/tooling/llvm-vectorization.js --emit=llvm-ir -o - --print=passes -O1 2>&1 >/dev/null | FileCheck %s --check-prefix=REPORT --implicit-check-not=slp-vectorizer
// RUN: %tsllvm build %e2e/tooling/llvm-vectorization.js --emit=llvm-ir -o - --print=passes -O2 2>&1 >/dev/null | FileCheck %s --check-prefixes=REPORT,LOOP,SLP
// RUN: %tsllvm build %e2e/tooling/llvm-vectorization.js --emit=llvm-ir -o - --print=passes -Os 2>&1 >/dev/null | FileCheck %s --check-prefixes=REPORT,LOOP,SLP
// RUN: %tsllvm build %e2e/tooling/llvm-vectorization.js --emit=llvm-ir -o - --print=passes -Oz 2>&1 >/dev/null | FileCheck %s --check-prefixes=REPORT,SIZE,SLP
// RUN: %tsllvm build %e2e/tooling/llvm-vectorization.js --emit=llvm-ir -o - --print=passes -O2 -Xllvm -tsllvm-slp-vectorize=false -Xllvm -tsllvm-loop-vectorize=false -Xllvm -tsllvm-loop-interleave=false 2>&1 >/dev/null | FileCheck %s --check-prefixes=REPORT,DISABLED --implicit-check-not=slp-vectorizer

// REPORT: LLVM pipeline:
// LOOP-SAME: loop-vectorize<no-interleave-forced-only;no-vectorize-forced-only;
// SIZE-SAME: loop-vectorize<no-interleave-forced-only;vectorize-forced-only;
// DISABLED-SAME: loop-vectorize<interleave-forced-only;vectorize-forced-only;
// SLP-SAME: slp-vectorizer
