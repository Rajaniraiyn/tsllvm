// RUN: %tsllvm build %e2e/numbers/numeric-fast-edges.js --emit=llvm-ir -o - -O0 | FileCheck %s --check-prefix=NANBOX
// RUN: %tsllvm build %e2e/numbers/numeric-fast-edges.js --emit=llvm-ir -o - -O0 -C value-encoding=jsc | FileCheck %s --check-prefix=JSC

// NANBOX-LABEL: define internal {{.*}}i64 @tsllvm_rt_binary_mul(
// NANBOX: icmp ult i64 {{.*}}, -2251799813685248
// NANBOX: fmul double
// NANBOX: call {{.*}}@numeric_mul_slow(

// JSC-LABEL: define internal {{.*}}i64 @tsllvm_rt_binary_shr_wide(
// JSC: icmp u{{ge|gt|le|lt}} i64 {{.*}}, {{56294995342131[12]}}
// JSC: fptosi double {{.*}} to i64
// JSC: lshr i32
// JSC: call {{.*}}@numeric_shr_slow(
